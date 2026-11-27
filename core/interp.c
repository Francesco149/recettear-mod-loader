// core/interp.c — high refresh: record the D3D9 stream per frame, match frame k to k-1, replay k at α.  See interp.h.
#define CINTERFACE
#define COBJMACROS
#include <windows.h>
#include <d3d9.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "interp.h"
#include "config.h"
#include "gfx.h"
#include "d3d9_shim.h"
#include "lockstep.h"
#include "callsite.h"
#include "executor.h"
#include "loader_internal.h"
#include "lua.h"
#include "lauxlib.h"

// vtable indices of IDirect3DDevice9 (d3d9.h order; the generated IREC_* enum is shim-private)
enum {
    M_UpdateSurface = 30, M_UpdateTexture = 31, M_StretchRect = 34, M_ColorFill = 35, M_SetRenderTarget = 37,
    M_SetDepthStencilSurface = 39, M_BeginScene = 41, M_EndScene = 42, M_Clear = 43, M_SetTransform = 44,
    M_MultiplyTransform = 46, M_SetViewport = 47, M_SetMaterial = 49, M_SetLight = 51, M_LightEnable = 53,
    M_SetClipPlane = 55, M_SetRenderState = 57, M_SetClipStatus = 62, M_SetTexture = 65, M_SetTextureStageState = 67,
    M_SetSamplerState = 69, M_SetPaletteEntries = 71, M_SetCurrentTexturePalette = 73, M_SetScissorRect = 75,
    M_SetSoftwareVertexProcessing = 77, M_SetNPatchMode = 79, M_DrawPrimitive = 81, M_DrawIndexedPrimitive = 82,
    M_DrawPrimitiveUP = 83, M_DrawIndexedPrimitiveUP = 84, M_SetVertexDeclaration = 87, M_SetFVF = 89,
    M_SetVertexShader = 92, M_SetVertexShaderConstantF = 94, M_SetVertexShaderConstantI = 96,
    M_SetVertexShaderConstantB = 98, M_SetStreamSource = 100, M_SetStreamSourceFreq = 102, M_SetIndices = 104,
    M_SetPixelShader = 107, M_SetPixelShaderConstantF = 109, M_SetPixelShaderConstantI = 111,
    M_SetPixelShaderConstantB = 113, M_NMETHODS = 119,
};
static const char *method_name(int m) {
    static const char *const N[] = { [5] = "EvictManagedResources", [21] = "SetGammaRamp", [32] = "GetRenderTargetData",
        [33] = "GetFrontBufferData", [46] = "MultiplyTransform", [59] = "CreateStateBlock", [60] = "BeginStateBlock",
        [61] = "EndStateBlock", [85] = "ProcessVertices", [115] = "DrawRectPatch", [116] = "DrawTriPatch" };
    return m >= 0 && m < (int)(sizeof N / sizeof N[0]) && N[m] ? N[m] : "?";
}

volatile int g_irec_on;

// ── settings ──
static int   g_fps;          // 0 = retail (60); > 60 = interpolate to this rate; -1 = auto (monitor)
static int   g_census;
static float g_maxd = 4.0f;
static int   g_twod;
static int   g_sync = 1;
static int g_offscreen = 0;    // interp_offscreen=1: replays also redraw off-screen targets (the old behaviour)
static double g_margin = 4.0;   // interp_margin (ms): extra delay so the shown moment stays inside a recorded pair     // interp_sync: sample α at the vblank the frame is shown on (present cadence), not at submit
static IDirect3DDevice9 *g_real;
static int   g_lost;

// ── commands ──
// [Cmd][u32 arg[n]][u8 kind[n], padded to 4][blobs, each padded to 4]; a blob arg = its offset from the Cmd (0 = NULL)
typedef struct { uint16_t m; uint8_t n; uint8_t pad; uint32_t len; } Cmd;
static inline uint32_t *cmd_args(const Cmd *c)  { return (uint32_t *)(c + 1); }
static inline uint8_t  *cmd_kinds(const Cmd *c) { return (uint8_t *)(cmd_args(c) + c->n); }
static inline const uint8_t *cmd_blob(const Cmd *c, int i) {
    uint32_t o = cmd_args(c)[i]; return o ? (const uint8_t *)c + o : NULL;
}
#define PAD4(x) (((x) + 3u) & ~3u)

typedef struct { uint8_t *p; uint32_t n, cap; } Buf;
static void *buf_take(Buf *b, uint32_t n) {
    if (b->n + n > b->cap) {
        uint32_t c = b->cap ? b->cap : 65536;
        while (c < b->n + n) c *= 2;
        uint8_t *q = (uint8_t *)realloc(b->p, c);
        if (!q) return NULL;
        b->p = q; b->cap = c;
    }
    void *r = b->p + b->n; b->n += n; return r;
}

// ── frames ──
typedef struct { float w[16], v[16], p[16]; } Xf;
enum { DK_DP, DK_DIP, DK_DPUP, DK_DIPUP };
typedef struct {
    uint32_t off;        // the draw's Cmd in cmds
    uint32_t sig;
    int32_t  xf;         // index into x[]
    int32_t  match;      // the previous frame's draw, -1 = none (snap)
    float    a[3];       // anchor: UP centroid (×WORLD unless pre-transformed) or the WORLD translation
    uint8_t  kind, rhw, pos, lerp;   // lerp: 1 = transforms differ, 2 = UP positions differ, 4 = and the shape: frame k's vertices unblended
    uint32_t data, stride, v0, nv;   // UP: blob arg index, stride, first + count of the vertices used
} Draw;
typedef struct {
    Buf cmds, pre;       // the frame's calls; the device state when it began (stateful calls only)
    Draw *d; int nd, cd;
    Xf *x; int nx, cx;
    void **refs; int nref, cref;
    double t_ms, tick_ms; // nominal tick time (retail's clock) + tick length
    float cam_v[16];      // retail's house view 0x73de29c when the frame ended (draws with this VIEW = the camera's)
    int notes, conflict, ok;
    int offscreen;        // draws / clears into a target that isn't the game's picture: shown as drawn, never replayed
} Frame;
#define NFR 4
static Frame g_fr[NFR];
static int g_rec = 0, g_cur = -1, g_prev = -1, g_old = -1;   // slots: recording, k, k-1, k-2

// recorder mirrors
static Xf  g_xf;
static int g_xf_dirty = 1;
static uint32_t g_tex0, g_vb0, g_vb0_off, g_vb0_stride, g_ib, g_fvf, g_rt0, g_decl;

// stats
static struct {
    uint64_t offscreen_frames, reshaped, frames, replays, presents, draws, up_bytes, matched, lerped, snapped, conflicts, real_presents;
    uint32_t notes[M_NMETHODS];
    double ms_replay, last_alpha;
    uint32_t last_draws, last_matched, last_lerped, last_cmds, last_bytes;
} S;
static double g_stat_t0;
#define TRACE_N 1024
static struct { double t, after, st; float alpha, raw; uint32_t frame; } g_trace[TRACE_N];   // the last presents (interp_trace)
static uint32_t g_ntrace;
static float g_late_tick[TRACE_N];   // per recorded frame: real render time − nominal tick time (ms)
static uint32_t g_nlate;

static double qpc_ms(void) {
    static LARGE_INTEGER f;
    LARGE_INTEGER c;
    if (!f.QuadPart) QueryPerformanceFrequency(&f);
    QueryPerformanceCounter(&c);
    return (double)c.QuadPart * 1000.0 / (double)f.QuadPart;
}

// ── held resources (COM refs a frame holds) → which frames hold them, for lock conflicts ──
#define RMAP 16384
static struct { void *p; uint8_t mask; } g_rmap[RMAP];
static CRITICAL_SECTION g_rcs;
static int g_rcs_ok;
static inline uint32_t ph(void *p) { uint32_t x = (uint32_t)(uintptr_t)p; x ^= x >> 16; x *= 0x7feb352d; x ^= x >> 15; return x; }
static void rmap_set(void *p, int slot) {
    uint32_t i = ph(p) & (RMAP - 1);
    for (int k = 0; k < RMAP; k++, i = (i + 1) & (RMAP - 1)) {
        if (g_rmap[i].p == p) { g_rmap[i].mask |= (uint8_t)(1 << slot); return; }
        if (!g_rmap[i].p) { g_rmap[i].p = p; g_rmap[i].mask = (uint8_t)(1 << slot); return; }
    }
}
static uint8_t rmap_get(void *p) {
    uint32_t i = ph(p) & (RMAP - 1);
    for (int k = 0; k < RMAP; k++, i = (i + 1) & (RMAP - 1)) {
        if (g_rmap[i].p == p) return g_rmap[i].mask;
        if (!g_rmap[i].p) return 0;
    }
    return 0;
}
static void rmap_rebuild(void) {   // after a frame dropped its refs (tombstone-free: rebuild from the live frames)
    memset(g_rmap, 0, sizeof g_rmap);
    for (int s = 0; s < NFR; s++)
        for (int i = 0; i < g_fr[s].nref; i++) rmap_set(g_fr[s].refs[i], s);
}

static void frame_ref(Frame *f, int slot, void *p) {
    if (!p) return;
    IUnknown_AddRef((IUnknown *)p);
    if (f->nref == f->cref) {
        int c = f->cref ? f->cref * 2 : 1024;
        void **q = (void **)realloc(f->refs, (size_t)c * sizeof *q);
        if (!q) { IUnknown_Release((IUnknown *)p); return; }
        f->refs = q; f->cref = c;
    }
    f->refs[f->nref++] = p;
    if (g_rcs_ok) { EnterCriticalSection(&g_rcs); rmap_set(p, slot); LeaveCriticalSection(&g_rcs); }
}
static void frame_clear(Frame *f) {
    for (int i = 0; i < f->nref; i++) IUnknown_Release((IUnknown *)f->refs[i]);
    f->nref = 0; f->cmds.n = 0; f->pre.n = 0; f->nd = 0; f->nx = 0;
    f->notes = f->conflict = f->ok = f->offscreen = 0; f->t_ms = f->tick_ms = 0;
}

// ── shadow: the device's current value per state key ──
#define SMAP 8192
typedef struct { uint32_t key; uint32_t len, cap; uint8_t *data; } Sh;
static Sh g_sh[SMAP];
static int g_nsh;
static uint32_t state_key(const Cmd *c) {
    const uint32_t *a = cmd_args(c);
    uint32_t sub;
    switch (c->m) {
    case M_SetRenderState: sub = a[0] & 0xfff; break;
    case M_SetTextureStageState: sub = ((a[0] & 0xff) << 6) | (a[1] & 0x3f); break;
    case M_SetSamplerState: sub = ((a[0] & 0x1ff) << 5) | (a[1] & 0x1f); break;
    case M_SetTransform: case M_SetTexture: sub = a[0] & 0x3ff; break;
    case M_SetStreamSource: case M_SetStreamSourceFreq: case M_SetClipPlane: case M_SetRenderTarget: sub = a[0] & 0xff; break;
    case M_SetLight: case M_LightEnable: case M_SetPaletteEntries: sub = a[0] & 0xfffff; break;
    case M_SetVertexShaderConstantF: case M_SetVertexShaderConstantI: case M_SetVertexShaderConstantB:
    case M_SetPixelShaderConstantF: case M_SetPixelShaderConstantI: case M_SetPixelShaderConstantB: sub = a[0] & 0xffff; break;
    case M_SetVertexDeclaration: return ((uint32_t)(M_SetFVF + 1) << 20);   // one key: the last of FVF / declaration wins
    case M_SetDepthStencilSurface: case M_SetViewport: case M_SetMaterial: case M_SetClipStatus:
    case M_SetCurrentTexturePalette: case M_SetScissorRect: case M_SetSoftwareVertexProcessing: case M_SetNPatchMode:
    case M_SetFVF: case M_SetVertexShader: case M_SetIndices: case M_SetPixelShader: sub = 0; break;
    default: return 0;
    }
    return ((uint32_t)(c->m + 1) << 20) | sub;
}
static Sh *sh_find(uint32_t key, int create) {
    uint32_t i = (key * 2654435761u) & (SMAP - 1);
    for (int k = 0; k < SMAP; k++, i = (i + 1) & (SMAP - 1)) {
        if (g_sh[i].key == key) return &g_sh[i];
        if (!g_sh[i].key) {
            if (!create || g_nsh >= SMAP * 3 / 4) return NULL;
            g_sh[i].key = key; g_nsh++; return &g_sh[i];
        }
    }
    return NULL;
}
static void sh_set(const Cmd *c, uint32_t key) {
    Sh *e = sh_find(key, 1);
    if (!e) return;
    if (e->cap < c->len) {
        uint8_t *q = (uint8_t *)realloc(e->data, c->len);
        if (!q) return;
        e->data = q; e->cap = c->len;
    }
    memcpy(e->data, c, c->len); e->len = c->len;
}
static int sh_same(const Cmd *c, uint32_t key) {
    Sh *e = sh_find(key, 0);
    return e && e->len == c->len && !memcmp(e->data, c, c->len);
}
static void sh_reset(void) {
    for (int i = 0; i < SMAP; i++) { free(g_sh[i].data); }
    memset(g_sh, 0, sizeof g_sh); g_nsh = 0;
}

static int is_xf_key(uint32_t key) {
    uint32_t m = (key >> 20) - 1, sub = key & 0xfffff;
    return m == M_SetTransform && (sub == D3DTS_WORLD || sub == D3DTS_VIEW || sub == D3DTS_PROJECTION);
}

// The device state a frame starts from: every shadow entry, render target + depth first (SetRenderTarget resets
// the viewport), COM args held by the frame.
static void frame_snapshot_pre(Frame *f, int slot) {
    for (int pass = 0; pass < 2; pass++)
        for (int i = 0; i < SMAP; i++) {
            Sh *e = &g_sh[i];
            if (!e->key || !e->len) continue;
            uint32_t m = (e->key >> 20) - 1;
            int first = m == M_SetRenderTarget || m == M_SetDepthStencilSurface;
            if (first != (pass == 0)) continue;
            Cmd *c = (Cmd *)buf_take(&f->pre, e->len);
            if (!c) return;
            memcpy(c, e->data, e->len);
            for (int k = 0; k < c->n; k++) if (cmd_kinds(c)[k] == IR_COM) frame_ref(f, slot, (void *)(uintptr_t)cmd_args(c)[k]);
        }
}

// ── recording ──
unsigned irec_vcount(unsigned pt, unsigned n) {
    switch (pt) {
    case D3DPT_POINTLIST: return n;
    case D3DPT_LINELIST: return n * 2;
    case D3DPT_LINESTRIP: return n + 1;
    case D3DPT_TRIANGLELIST: return n * 3;
    case D3DPT_TRIANGLESTRIP: case D3DPT_TRIANGLEFAN: return n + 2;
    default: return 0;
    }
}

void irec_note(int m) {
    if (m >= 0 && m < M_NMETHODS) S.notes[m]++;
    g_fr[g_rec].notes++;
}

static uint32_t mix(uint32_t h, uint32_t v) { h ^= v + 0x9e3779b9u + (h << 6) + (h >> 2); return h; }

static void mat_mul_pt(const float *m, const float *p, float *o) {   // row vector × D3D row-major matrix
    for (int j = 0; j < 3; j++) o[j] = p[0] * m[0 * 4 + j] + p[1] * m[1 * 4 + j] + p[2] * m[2 * 4 + j] + m[3 * 4 + j];
}

static void add_draw(Frame *f, const Cmd *c) {
    if (f->nd == f->cd) {
        int n = f->cd ? f->cd * 2 : 512;
        Draw *q = (Draw *)realloc(f->d, (size_t)n * sizeof *q);
        if (!q) return;
        f->d = q; f->cd = n;
    }
    if (g_xf_dirty || !f->nx) {
        if (f->nx == f->cx) {
            int n = f->cx ? f->cx * 2 : 256;
            Xf *q = (Xf *)realloc(f->x, (size_t)n * sizeof *q);
            if (!q) return;
            f->x = q; f->cx = n;
        }
        f->x[f->nx++] = g_xf; g_xf_dirty = 0;
    }
    Draw *d = &f->d[f->nd++];
    memset(d, 0, sizeof *d);
    const uint32_t *a = cmd_args(c);
    d->off = (uint32_t)((const uint8_t *)c - f->cmds.p);
    d->xf = f->nx - 1;
    d->match = -1;
    uint32_t h = mix(0x1234567u, c->m);
    for (int i = 0; i < c->n; i++) if (cmd_kinds(c)[i] != IR_BLOB) h = mix(h, a[i]);
    h = mix(mix(mix(h, g_tex0), g_rt0), g_fvf ? g_fvf : g_decl);
    int pt_xyzrhw = (g_fvf & D3DFVF_POSITION_MASK) == D3DFVF_XYZRHW;
    int pt_xyz = g_fvf && !pt_xyzrhw && (g_fvf & D3DFVF_POSITION_MASK) != 0;
    d->rhw = (uint8_t)pt_xyzrhw;
    if (c->m == M_DrawPrimitiveUP || c->m == M_DrawIndexedPrimitiveUP) {
        d->kind = c->m == M_DrawPrimitiveUP ? DK_DPUP : DK_DIPUP;
        d->data = c->m == M_DrawPrimitiveUP ? 2 : 6;
        d->stride = c->m == M_DrawPrimitiveUP ? a[3] : a[7];
        d->v0 = c->m == M_DrawPrimitiveUP ? 0 : a[1];
        d->nv = c->m == M_DrawPrimitiveUP ? irec_vcount(a[0], a[1]) : a[2];
        const uint8_t *v = cmd_blob(c, (int)d->data);
        d->pos = (uint8_t)((pt_xyz || pt_xyzrhw) && v && d->stride >= 12 && d->nv);
        if (d->pos) {
            float s[3] = { 0, 0, 0 };
            for (uint32_t i = 0; i < d->nv; i++) {
                const float *p = (const float *)(v + (size_t)(d->v0 + i) * d->stride);
                s[0] += p[0]; s[1] += p[1]; s[2] += p[2];
            }
            for (int j = 0; j < 3; j++) s[j] /= (float)d->nv;
            if (pt_xyzrhw) { d->a[0] = s[0]; d->a[1] = s[1]; d->a[2] = 0; }
            else mat_mul_pt(g_xf.w, s, d->a);
        }
    } else {
        d->kind = c->m == M_DrawPrimitive ? DK_DP : DK_DIP;
        h = mix(mix(mix(mix(h, g_vb0), g_vb0_off), g_vb0_stride), g_ib);
        d->a[0] = g_xf.w[12]; d->a[1] = g_xf.w[13]; d->a[2] = g_xf.w[14];
    }
    d->sig = h;
    S.draws++;
}

void irec_call(int m, int n, const IrecArg *A) {
    if (GetCurrentThreadId() != exec_main_tid()) {   // only the engine thread records; anything else = frame not replayable
        g_fr[g_rec].conflict = 1; S.conflicts++; return;
    }
    Frame *f = &g_fr[g_rec];
    uint32_t len = (uint32_t)sizeof(Cmd) + 4u * (uint32_t)n + PAD4((uint32_t)n);
    for (int i = 0; i < n; i++) if (A[i].kind == IR_BLOB) len += PAD4(A[i].size);
    uint32_t at = f->cmds.n;
    Cmd *c = (Cmd *)buf_take(&f->cmds, len);
    if (!c) { f->conflict = 1; return; }
    c->m = (uint16_t)m; c->n = (uint8_t)n; c->pad = 0; c->len = len;
    uint32_t *a = cmd_args(c);
    uint8_t *k = cmd_kinds(c);
    memset(k, 0, PAD4((uint32_t)n));
    uint32_t bo = (uint32_t)sizeof(Cmd) + 4u * (uint32_t)n + PAD4((uint32_t)n);
    for (int i = 0; i < n; i++) {
        k[i] = (uint8_t)A[i].kind;
        if (A[i].kind == IR_BLOB) {
            if (A[i].v && A[i].size) {
                memcpy((uint8_t *)c + bo, (const void *)(uintptr_t)A[i].v, A[i].size);
                a[i] = bo; bo += PAD4(A[i].size);
            } else a[i] = 0;
        } else {
            a[i] = A[i].v;
            if (A[i].kind == IR_COM && A[i].v) frame_ref(f, g_rec, (void *)(uintptr_t)A[i].v);
        }
    }
    (void)at;
    uint32_t key = state_key(c);
    if (key) sh_set(c, key);
    switch (m) {
    case M_SetTransform: {
        const float *mx = (const float *)cmd_blob(c, 1);
        if (!mx) break;
        float *dst = a[0] == D3DTS_WORLD ? g_xf.w : a[0] == D3DTS_VIEW ? g_xf.v : a[0] == D3DTS_PROJECTION ? g_xf.p : NULL;
        if (dst && memcmp(dst, mx, 64)) { memcpy(dst, mx, 64); g_xf_dirty = 1; }
        break;
    }
    case M_MultiplyTransform: irec_note(m); break;
    case M_SetTexture: if (a[0] == 0) g_tex0 = a[1]; break;
    case M_SetStreamSource: if (a[0] == 0) { g_vb0 = a[1]; g_vb0_off = a[2]; g_vb0_stride = a[3]; } break;
    case M_SetIndices: g_ib = a[0]; break;
    case M_SetFVF: g_fvf = a[0]; g_decl = 0; break;
    case M_SetVertexDeclaration: g_decl = a[0]; g_fvf = 0; break;
    case M_SetRenderTarget: if (a[0] == 0) g_rt0 = a[1]; break;
    case M_DrawPrimitive: case M_DrawIndexedPrimitive: case M_DrawPrimitiveUP: case M_DrawIndexedPrimitiveUP:
        add_draw(f, c);
        if (m == M_DrawPrimitiveUP || m == M_DrawIndexedPrimitiveUP) { g_vb0 = 0; g_vb0_off = 0; g_vb0_stride = 0; }   // D3D9 UP resets stream 0
        if (m == M_DrawIndexedPrimitiveUP) g_ib = 0;
        break;
    default: break;
    }
}

// d3d8to9: a resource is about to be written.  A frame that holds it would replay the new pixels / vertices.
void rml_res_lock(void *res9, int is_surface) {
    if (!g_irec_on || !res9 || !g_rcs_ok) return;
    void *key = res9;
    IDirect3DBaseTexture9 *tex = NULL;
    if (is_surface && SUCCEEDED(IDirect3DSurface9_GetContainer((IDirect3DSurface9 *)res9, &IID_IDirect3DBaseTexture9,
                                                               (void **)&tex)) && tex) {
        key = tex; IDirect3DBaseTexture9_Release(tex);
    }
    EnterCriticalSection(&g_rcs);
    uint8_t mk = rmap_get(key);
    if (!mk && key != res9) mk = rmap_get(res9);
    LeaveCriticalSection(&g_rcs);
    if (!mk) return;
    S.conflicts++;
    for (int s = 0; s < NFR; s++) if (mk & (1 << s)) g_fr[s].conflict = 1;
}

// ── matching (frame k = cur against k-1 = prev) ──
#define MHASH 2048
static int   g_mhead[MHASH], *g_mnext, g_mcap;
static uint8_t *g_mused;
static void match_frames(Frame *c, Frame *p) {
    if (p->nd > g_mcap) {
        int n = p->nd * 2;
        int *q = (int *)realloc(g_mnext, (size_t)n * sizeof *q);
        uint8_t *u = (uint8_t *)realloc(g_mused, (size_t)n);
        if (!q || !u) { free(q); free(u); g_mnext = NULL; g_mused = NULL; g_mcap = 0; return; }
        g_mnext = q; g_mused = u; g_mcap = n;
    }
    for (int i = 0; i < MHASH; i++) g_mhead[i] = -1;
    static int tail[MHASH];
    for (int j = 0; j < p->nd; j++) {
        uint32_t b = p->d[j].sig & (MHASH - 1);
        g_mnext[j] = -1; g_mused[j] = 0;
        if (g_mhead[b] < 0) g_mhead[b] = j; else g_mnext[tail[b]] = j;
        tail[b] = j;
    }
    float maxd2 = g_maxd * g_maxd, max2d = 64.0f * 64.0f;
    uint32_t matched = 0, lerped = 0;
    for (int i = 0; i < c->nd; i++) {
        Draw *d = &c->d[i];
        d->match = -1; d->lerp = 0;
        if (d->rhw && !g_twod) continue;
        int best = -1; float bd = 3.4e38f;
        for (int j = g_mhead[d->sig & (MHASH - 1)]; j >= 0; j = g_mnext[j]) {
            const Draw *q = &p->d[j];
            if (g_mused[j] || q->sig != d->sig || q->pos != d->pos || q->nv != d->nv) continue;
            float dx = q->a[0] - d->a[0], dy = q->a[1] - d->a[1], dz = q->a[2] - d->a[2];
            float dd = dx * dx + dy * dy + dz * dz;
            if (dd < bd) { bd = dd; best = j; }
        }
        if (best < 0 || bd > (d->rhw ? max2d : maxd2)) continue;
        const Draw *q = &p->d[best];
        const Xf *xa = &p->x[q->xf], *xb = &c->x[d->xf];
        // a camera cut snaps: the view's rotation or position jumped
        float rv = 0, tv = 0;
        for (int r = 0; r < 3; r++) for (int s = 0; s < 3; s++) rv = fmaxf(rv, fabsf(xa->v[r * 4 + s] - xb->v[r * 4 + s]));
        for (int s = 12; s < 15; s++) tv = fmaxf(tv, fabsf(xa->v[s] - xb->v[s]));
        if (rv > 0.35f || tv > 3.0f * g_maxd) continue;
        g_mused[best] = 1;
        d->match = best;
        matched++;
        if (!d->rhw && memcmp(xa, xb, sizeof *xa)) d->lerp |= 1;
        if (d->pos) {
            const uint8_t *va = cmd_blob((const Cmd *)(p->cmds.p + q->off), (int)q->data);
            const uint8_t *vb = cmd_blob((const Cmd *)(c->cmds.p + d->off), (int)d->data);
            if (va && vb && memcmp(va + (size_t)q->v0 * q->stride, vb + (size_t)d->v0 * d->stride, (size_t)d->nv * d->stride)) {
                d->lerp |= 2;
                // Did the shape change, or did it only move?  A sprite is several quads cut from its sheet; another
                // animation frame = other quads in another order, so vertex i of frame k-1 and vertex i of frame k
                // are unrelated points and blending them tears the sprite (the owner's flicker on Louie at every
                // animation step).  Uniform displacement (within 10 % of the shape's size: a turning billboard
                // passes) → per-vertex blend; else frame k's vertices as they are (lerp & 4).  The actor's movement is
                // in its WORLD matrix (the tiles are in its local space: 32-unit cells around its origin), which still
                // blends; moving the new shape along the centroids' path instead (S12.3) slid the sprite by a
                // fraction of a cell whenever the set of non-empty tiles changed — a jitter in the idle bob (S12.4).
                float m[3] = { 0, 0, 0 }, lo[3] = { 3.4e38f, 3.4e38f, 3.4e38f }, hi[3] = { -3.4e38f, -3.4e38f, -3.4e38f };
                for (uint32_t i = 0; i < d->nv; i++) {
                    const float *pa = (const float *)(va + (size_t)(q->v0 + i) * q->stride);
                    const float *pb = (const float *)(vb + (size_t)(d->v0 + i) * d->stride);
                    for (int k = 0; k < 3; k++) {
                        m[k] += pb[k] - pa[k];
                        if (pb[k] < lo[k]) lo[k] = pb[k];
                        if (pb[k] > hi[k]) hi[k] = pb[k];
                    }
                }
                for (int k = 0; k < 3; k++) m[k] /= (float)d->nv;
                float ext2 = 0, dev2 = 0;
                for (int k = 0; k < 3; k++) ext2 += (hi[k] - lo[k]) * (hi[k] - lo[k]);
                for (uint32_t i = 0; i < d->nv; i++) {
                    const float *pa = (const float *)(va + (size_t)(q->v0 + i) * q->stride);
                    const float *pb = (const float *)(vb + (size_t)(d->v0 + i) * d->stride);
                    float e = 0;
                    for (int k = 0; k < 3; k++) { float t = pb[k] - pa[k] - m[k]; e += t * t; }
                    if (e > dev2) dev2 = e;
                }
                if (dev2 > 0.01f * ext2) { d->lerp |= 4; S.reshaped++; }
            }
        }
        if (d->lerp) lerped++;
    }
    S.matched += matched; S.lerped += lerped; S.snapped += (uint64_t)(c->nd - (int)matched);
    S.last_draws = (uint32_t)c->nd; S.last_matched = matched; S.last_lerped = lerped;
}

// ── replay ──
typedef HRESULT (WINAPI *F0)(void *);
typedef HRESULT (WINAPI *F1)(void *, uint32_t);
typedef HRESULT (WINAPI *F2)(void *, uint32_t, uint32_t);
typedef HRESULT (WINAPI *F3)(void *, uint32_t, uint32_t, uint32_t);
typedef HRESULT (WINAPI *F4)(void *, uint32_t, uint32_t, uint32_t, uint32_t);
typedef HRESULT (WINAPI *F5)(void *, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t);
typedef HRESULT (WINAPI *F6)(void *, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t);
typedef HRESULT (WINAPI *F7)(void *, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t);
typedef HRESULT (WINAPI *F8)(void *, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t);
static void issue(const Cmd *c, const void *data_override, int data_arg) {
    uint32_t v[8] = { 0 };
    const uint32_t *a = cmd_args(c);
    const uint8_t *k = cmd_kinds(c);
    for (int i = 0; i < c->n && i < 8; i++)
        v[i] = k[i] == IR_BLOB ? (uint32_t)(uintptr_t)(i == data_arg && data_override ? data_override : (const void *)cmd_blob(c, i)) : a[i];
    void *fn = (*(void ***)g_real)[c->m];
    void *t = g_real;
    switch (c->n) {
    case 0: ((F0)fn)(t); break;
    case 1: ((F1)fn)(t, v[0]); break;
    case 2: ((F2)fn)(t, v[0], v[1]); break;
    case 3: ((F3)fn)(t, v[0], v[1], v[2]); break;
    case 4: ((F4)fn)(t, v[0], v[1], v[2], v[3]); break;
    case 5: ((F5)fn)(t, v[0], v[1], v[2], v[3], v[4]); break;
    case 6: ((F6)fn)(t, v[0], v[1], v[2], v[3], v[4], v[5]); break;
    case 7: ((F7)fn)(t, v[0], v[1], v[2], v[3], v[4], v[5], v[6]); break;
    case 8: ((F8)fn)(t, v[0], v[1], v[2], v[3], v[4], v[5], v[6], v[7]); break;
    default: break;
    }
}

static const float IDENT[16] = { 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1 };
static void sh_matrix(uint32_t state, float *out) {
    Sh *e = sh_find(((uint32_t)(M_SetTransform + 1) << 20) | state, 0);
    const uint8_t *b = e && e->len ? cmd_blob((const Cmd *)e->data, 1) : NULL;
    memcpy(out, b ? (const float *)b : IDENT, 64);
}
static void put_xf(Xf *dev, const Xf *want) {
    if (memcmp(dev->w, want->w, 64)) { IDirect3DDevice9_SetTransform(g_real, D3DTS_WORLD, (const D3DMATRIX *)want->w); memcpy(dev->w, want->w, 64); }
    if (memcmp(dev->v, want->v, 64)) { IDirect3DDevice9_SetTransform(g_real, D3DTS_VIEW, (const D3DMATRIX *)want->v); memcpy(dev->v, want->v, 64); }
    if (memcmp(dev->p, want->p, 64)) { IDirect3DDevice9_SetTransform(g_real, D3DTS_PROJECTION, (const D3DMATRIX *)want->p); memcpy(dev->p, want->p, 64); }
}
static void lerp16(const float *a, const float *b, float t, float *o) { for (int i = 0; i < 16; i++) o[i] = a[i] + (b[i] - a[i]) * t; }

static uint8_t *g_tmp; static size_t g_tmpcap;

// ── late view: a camera mode's pose sampled per refresh (mouse look at the display rate) ──
static lua_State *g_lateL;
static int g_late_ref = LUA_NOREF;
static uint32_t g_late_used;
typedef void *(WINAPI *LookAtFn)(float *, const float *, const float *, const float *);
typedef void *(WINAPI *RotZFn)(float *, float);
typedef void *(WINAPI *MulFn)(float *, const float *, const float *);
// retail's view build 0x40120c on our own buffers: LookAtRH(eye, target, up 0,1,0) × RotationZ(0x6051c4 / 2) — the
// exe's static D3DX (0x4a3b52, 0x4a368c, 0x4a2a10, pure) so the floats match retail's.
static void build_view(const float *eye, const float *tgt, float *out) {
    static const float up[3] = { 0, 1, 0 };
    float v[16], rz[16];
    ((LookAtFn)0x4a3b52u)(v, eye, tgt, up);
    ((RotZFn)0x4a368cu)(rz, *(volatile float *)0x6051c4u / 2.0f);
    ((MulFn)0x4a2a10u)(out, v, rz);
}
static int late_view(float alpha, float *out) {
    if (g_late_ref == LUA_NOREF || !g_lateL) return 0;
    lua_State *L = g_lateL;
    int top = lua_gettop(L);
    lua_rawgeti(L, LUA_REGISTRYINDEX, g_late_ref);
    lua_pushnumber(L, alpha);
    int ok = 0;
    if (lua_pcall(L, 1, 6, 0) == 0) {
        float e[3], t[3];
        ok = 1;
        for (int i = 0; i < 6; i++) {
            if (!lua_isnumber(L, top + 1 + i)) { ok = 0; break; }
            (i < 3 ? e : t)[i % 3] = (float)lua_tonumber(L, top + 1 + i);
        }
        if (ok) build_view(e, t, out);
    } else {
        ml_log("[interp] late view: %s — dropped", lua_tostring(L, -1));
        luaL_unref(L, LUA_REGISTRYINDEX, g_late_ref); g_late_ref = LUA_NOREF;
    }
    lua_settop(L, top);
    return ok;
}

// Off-screen passes.  Almost every frame draws only into the game's picture (the shim's game target).  Retail has two
// off-screen targets (the scene RT 0x73de648 and the 1280x256 blur RT 0x73de64c, made at 0x47ae65) and three users,
// all in the render function's fade system (0x4547ab / 0x45404b / 0x454191; openrecet engine-quirks 123):
//   - pause / skip prompt (0x6a4999c): ONE frame re-renders the scene into the RT, the next blurs it through both
//     targets (B <- A scaled down, A <- B x 12 zoomed quads), later frames only draw A;
//   - snapshot crossfade (0x6a49990, 0x4532b1): ONE frame captures the scene, 30 frames fade that picture out;
//   - "wobble" afterimage (0x6a49994, 0x4532bc(n), dungeon hits / skills, n = 16..80 frames): EVERY frame the live
//     scene goes into the RT and is laid over the uncleared picture at reduced alpha.
// A frame like that is not replayable: its off-screen passes read what they write (a replay blurred the pause
// picture again — the owner's "more blur than stock"), and the wobble accumulates in the picture itself.  So a frame
// with an off-screen pass is shown once, as the game drew it, and never replayed; for its length the picture runs
// at the game's own 60 with the game's exact look.  `interp_offscreen=1` restores the old behaviour.
static uint32_t frame_main_rt(const Frame *f, uint32_t *start_rt) {
    uint32_t rt = 0, main_rt = 0;
    for (uint32_t o = 0; o < f->pre.n;) {
        const Cmd *c = (const Cmd *)(f->pre.p + o); o += c->len;
        if (c->m == M_SetRenderTarget && cmd_args(c)[0] == 0) rt = cmd_args(c)[1];
    }
    *start_rt = main_rt = rt;
    for (uint32_t o = 0; o < f->cmds.n;) {
        const Cmd *c = (const Cmd *)(f->cmds.p + o); o += c->len;
        if (c->m == M_SetRenderTarget && cmd_args(c)[0] == 0) rt = cmd_args(c)[1];
        else if (c->m >= M_DrawPrimitive && c->m <= M_DrawIndexedPrimitiveUP) main_rt = rt;
    }
    return main_rt;
}
static int frame_offscreen(const Frame *f) {
    uint32_t game_rt = (uint32_t)(uintptr_t)shim9_game_target(), rt;
    frame_main_rt(f, &rt);                              // the target the frame began on (0 = never set: the game's)
    if (!game_rt) return 0;
    for (uint32_t o = 0; o < f->cmds.n;) {
        const Cmd *c = (const Cmd *)(f->cmds.p + o); o += c->len;
        if (c->m == M_SetRenderTarget && cmd_args(c)[0] == 0) rt = cmd_args(c)[1];
        else if (rt && rt != game_rt && ((c->m >= M_DrawPrimitive && c->m <= M_DrawIndexedPrimitiveUP) || c->m == M_Clear)) return 1;
    }
    return 0;
}
#define NCLR 16
typedef struct { uint32_t main_rt, rt, clr[NCLR]; int nclr; } Pass;
static void pass_begin(Pass *ps, const Frame *f) { ps->nclr = 0; ps->main_rt = frame_main_rt(f, &ps->rt); }
static void pass_cmd(Pass *ps, const Cmd *c) {      // before the command is issued
    const uint32_t *a = cmd_args(c);
    if (c->m == M_SetRenderTarget && a[0] == 0) ps->rt = a[1];
    else if (c->m == M_Clear && a[0] == 0 && (a[2] & 1 /* D3DCLEAR_TARGET */) && ps->nclr < NCLR) ps->clr[ps->nclr++] = ps->rt;
}
// Replay frame `ci` (its draws matched to its predecessor `pi`) at α; `u` = the late view's moment (α on the newest
// pair k-1 → k, α − 1 on k-2 → k-1).  Ends with the device back in the newest state (+ what the game set since).
static int replay_pair(int ci, int pi, float alpha, float u) {
    if (!g_real || ci < 0 || pi < 0) return 0;
    Frame *c = &g_fr[ci], *p = &g_fr[pi];
    if (!c->ok || (c->offscreen && !g_offscreen)) return 0;
    double t0 = qpc_ms();
    float late_v[16];
    int late = late_view(u, late_v);
    if (late) g_late_used++;
    Xf dev;
    sh_matrix(D3DTS_WORLD, dev.w); sh_matrix(D3DTS_VIEW, dev.v); sh_matrix(D3DTS_PROJECTION, dev.p);
    // the device state frame k began from
    for (uint32_t o = 0; o < c->pre.n;) {
        const Cmd *cmd = (const Cmd *)(c->pre.p + o);
        o += cmd->len;
        uint32_t key = state_key(cmd);
        if (!key || is_xf_key(key) || sh_same(cmd, key)) continue;
        issue(cmd, NULL, -1); sh_set(cmd, key);
    }
    int di = 0;
    for (uint32_t o = 0; o < c->cmds.n;) {
        const Cmd *cmd = (const Cmd *)(c->cmds.p + o);
        o += cmd->len;
        uint32_t key = state_key(cmd);
        if (key && is_xf_key(key)) { sh_set(cmd, key); continue; }   // set per draw below
        if (cmd->m >= M_DrawPrimitive && cmd->m <= M_DrawIndexedPrimitiveUP && di < c->nd) {
            const Draw *d = &c->d[di++];
            const Draw *q = d->match >= 0 ? &p->d[d->match] : NULL;
            Xf want;
            if (q && (d->lerp & 1)) {
                const Xf *xa = &p->x[q->xf], *xb = &c->x[d->xf];
                lerp16(xa->w, xb->w, alpha, want.w); lerp16(xa->v, xb->v, alpha, want.v); lerp16(xa->p, xb->p, alpha, want.p);
            } else want = c->x[d->xf];
            if (late && !d->rhw && !memcmp(c->x[d->xf].v, c->cam_v, 64)) memcpy(want.v, late_v, 64);   // the camera's draws
            put_xf(&dev, &want);
            if (q && (d->lerp & 2) && !(d->lerp & 4)) {
                const uint8_t *vb = cmd_blob(cmd, (int)d->data);
                const uint8_t *va = cmd_blob((const Cmd *)(p->cmds.p + q->off), (int)q->data);
                size_t total = (size_t)(d->v0 + d->nv) * d->stride;
                if (total > g_tmpcap) {
                    uint8_t *t = (uint8_t *)realloc(g_tmp, total);
                    if (!t) { issue(cmd, NULL, -1); continue; }
                    g_tmp = t; g_tmpcap = total;
                }
                memcpy(g_tmp, vb, total);
                for (uint32_t i = 0; i < d->nv; i++) {
                    float *o3 = (float *)(g_tmp + (size_t)(d->v0 + i) * d->stride);
                    const float *pa = (const float *)(va + (size_t)(q->v0 + i) * q->stride);
                    o3[0] = pa[0] + (o3[0] - pa[0]) * alpha;
                    o3[1] = pa[1] + (o3[1] - pa[1]) * alpha;
                    o3[2] = pa[2] + (o3[2] - pa[2]) * alpha;
                }
                issue(cmd, g_tmp, (int)d->data);
            } else issue(cmd, NULL, -1);
            continue;
        }
        issue(cmd, NULL, -1);
        if (key) sh_set(cmd, key);
    }
    // back to the device state the game left: the newest frame's end (= the recording's start) + what it set since
    const Frame *r = &g_fr[g_rec];
    for (uint32_t o = 0; o < r->pre.n;) {
        const Cmd *cmd = (const Cmd *)(r->pre.p + o);
        o += cmd->len;
        uint32_t key = state_key(cmd);
        if (!key || sh_same(cmd, key)) continue;
        if (!is_xf_key(key)) issue(cmd, NULL, -1);
        sh_set(cmd, key);
    }
    for (uint32_t o = 0; o < r->cmds.n;) {
        const Cmd *cmd = (const Cmd *)(r->cmds.p + o);
        o += cmd->len;
        uint32_t key = state_key(cmd);
        if (!key) continue;
        if (!is_xf_key(key)) issue(cmd, NULL, -1);
        sh_set(cmd, key);
    }
    Xf truth;
    sh_matrix(D3DTS_WORLD, truth.w); sh_matrix(D3DTS_VIEW, truth.v); sh_matrix(D3DTS_PROJECTION, truth.p);
    put_xf(&dev, &truth);
    S.replays++;
    S.ms_replay += qpc_ms() - t0;
    S.last_alpha = alpha;
    return 1;
}
static int replay(float alpha) { return replay_pair(g_cur, g_prev, alpha, alpha); }

// ── frame boundaries / pacing ──
static int    g_period_valid;
static double g_next_due, g_hz;
static int    g_done_at_1;
// The vblank grid, from Present returns: with vsync a Present that waited returns just after a vblank.  phase = a grid
// point locked onto those returns (one that took > 1/4 period), 10 % of each error per return (borderless / DWM
// returns jitter ~0.3 ms; exclusive ones ~0.05); the sample time of a frame = the last grid point at or before
// now (the frame shows a fixed number of refreshes later — a constant shift, so equal steps on screen; a later grid
// point would run past the newest tick: measured, α > 1 on a third of the presents).
static double g_vb_phase;
static int    g_vb_ok;

// fps auto on a ≤ 60 Hz display = retail (interpolating would only add a tick of latency)
int interp_active(void) { return g_real && g_fps != 0 && g_hz > 61 && !ls_active(); }

static double target_hz(void) {
    if (g_fps > 0) return g_fps;
    if (g_gfx.display == GFX_EXCLUSIVE && g_gfx.refresh > 0) return g_gfx.refresh;
    HWND h = (HWND)(uintptr_t)*(volatile uint32_t *)0x73dfc7cu;
    MONITORINFOEXA mi; memset(&mi, 0, sizeof mi); mi.cbSize = sizeof mi;
    DEVMODEA dm; memset(&dm, 0, sizeof dm); dm.dmSize = sizeof dm;
    HMONITOR m = MonitorFromWindow(h, MONITOR_DEFAULTTOPRIMARY);
    if (m && GetMonitorInfoA(m, (MONITORINFO *)&mi) && EnumDisplaySettingsA(mi.szDevice, ENUM_CURRENT_SETTINGS, &dm) &&
        dm.dmDisplayFrequency > 1)
        return dm.dmDisplayFrequency;
    return 60;
}

static void update_on(void) {
    int on = g_real && (g_census || g_fps != 0);
    if (on && !g_irec_on) {   // start clean: the shadow has to see every state from here on
        for (int s = 0; s < NFR; s++) frame_clear(&g_fr[s]);
        g_rec = 0; g_cur = g_prev = g_old = -1;
        g_xf_dirty = 1;
        g_tex0 = g_vb0 = g_vb0_off = g_vb0_stride = g_ib = g_fvf = g_rt0 = g_decl = 0;
    }
    if (!on && g_irec_on) {
        for (int s = 0; s < NFR; s++) frame_clear(&g_fr[s]);
        g_cur = g_prev = g_old = -1;
        if (g_rcs_ok) { EnterCriticalSection(&g_rcs); rmap_rebuild(); LeaveCriticalSection(&g_rcs); }
    }
    g_irec_on = on;
    g_hz = target_hz();
    g_period_valid = 0;
}

void interp_bringup(void) {
    const char *f = config_get_str("fps", "60");
    g_fps = !_stricmp(f, "auto") ? -1 : atoi(f);
    if (g_fps > 0 && g_fps <= 60) g_fps = 0;
    g_census = config_get_bool("interp_census", 0);
    const char *md = config_get_str("interp_maxd", "");
    if (md[0]) g_maxd = (float)atof(md);
    g_twod = config_get_bool("interp_2d", 0);
    g_sync = config_get_bool("interp_sync", 1);
    g_offscreen = config_get_bool("interp_offscreen", 0);
    const char *mg = config_get_str("interp_margin", "");
    if (mg[0]) g_margin = atof(mg);
    if (!g_rcs_ok) { InitializeCriticalSection(&g_rcs); g_rcs_ok = 1; }
    g_stat_t0 = qpc_ms();
    if (g_fps || g_census)
        ml_log("[interp] fps %s census %d maxd %.2f 2d %d", g_fps < 0 ? "auto" : f, g_census, (double)g_maxd, g_twod);
}

void interp_device(void *real9) {
    g_real = (IDirect3DDevice9 *)real9;
    sh_reset();
    g_irec_on = 0;
    if (g_real) interp_hook_loop();
    update_on();
    if (g_irec_on) ml_log("[interp] recording on (target %.0f Hz%s)", g_hz, interp_active() ? "" : ", census only");
}

void interp_drop(void) {
    for (int s = 0; s < NFR; s++) frame_clear(&g_fr[s]);
    g_cur = g_prev = g_old = -1; g_rec = 0;
    if (g_rcs_ok) { EnterCriticalSection(&g_rcs); rmap_rebuild(); LeaveCriticalSection(&g_rcs); }
    sh_reset();               // Reset: every device state is back at its default
    g_xf_dirty = 1;
    memcpy(g_xf.w, IDENT, 64); memcpy(g_xf.v, IDENT, 64); memcpy(g_xf.p, IDENT, 64);
    g_tex0 = g_vb0 = g_vb0_off = g_vb0_stride = g_ib = g_fvf = g_rt0 = g_decl = 0;
    g_lost = 0;
    g_hz = target_hz();       // a Reset may have changed the mode (exclusive refresh)
    g_period_valid = 0;
}
void interp_lost(void) { g_lost = 1; }
int  interp_device_lost(void) { return g_lost; }

// render pre: this tick's nominal time on retail's clock (0x73de61c = the tick's now, 0x73de624 = leftover thirds)
// and its length (frame table 0x5cbc58[speed 0x438ccd8], thirds of a ms)
void interp_tick_mark(void) {
    if (!g_irec_on) return;
    Frame *f = &g_fr[g_rec];
    uint32_t now = *(volatile uint32_t *)0x73de61cu, left = *(volatile uint32_t *)0x73de624u;
    uint32_t speed = *(volatile uint32_t *)0x438ccd8u;
    uint32_t thr = speed < 5 ? ((volatile uint32_t *)0x5cbc58u)[speed] : 50;
    f->t_ms = (double)now - (double)left / 3.0;
    f->tick_ms = (double)thr / 3.0;
    g_late_tick[g_nlate++ % TRACE_N] = (float)(qpc_ms() - f->t_ms);
}

static void log_stats(void) {
    double t = qpc_ms();
    if (t - g_stat_t0 < 10000.0) return;
    char notes[256]; int nn = 0; notes[0] = 0;
    for (int m = 0; m < M_NMETHODS; m++)
        if (S.notes[m] && nn < 200) nn += _snprintf(notes + nn, sizeof notes - (size_t)nn, " %s×%u", method_name(m), S.notes[m]);
    ml_log("[interp] %.0f s: frames %llu replays %llu presents %llu | draws/frame %.0f matched %.1f%% lerped %.1f%% | "
           "cmds %u bytes %u | conflicts %llu | replay %.3f ms | real presents %llu%s%s",
           (t - g_stat_t0) / 1000.0, (unsigned long long)S.frames, (unsigned long long)S.replays,
           (unsigned long long)S.presents, S.frames ? (double)S.draws / (double)S.frames : 0.0,
           S.draws ? 100.0 * (double)S.matched / (double)S.draws : 0.0,
           S.draws ? 100.0 * (double)S.lerped / (double)S.draws : 0.0, S.last_cmds, S.last_bytes,
           (unsigned long long)S.conflicts, S.replays ? S.ms_replay / (double)S.replays : 0.0,
           (unsigned long long)S.real_presents, nn ? " | notes" : "", notes);
    g_stat_t0 = t;
}

// The game's Present (frame k complete): rotate rec → cur → prev, match, decide who presents.
int interp_game_present(void) {
    if (!g_irec_on) return 0;
    Frame *f = &g_fr[g_rec];
    f->ok = !f->conflict && f->nd > 0;
    f->offscreen = frame_offscreen(f);
    if (f->offscreen) S.offscreen_frames++;
    memcpy(f->cam_v, (const void *)0x73de29cu, 64);
    S.frames++;
    S.last_cmds = 0; S.last_bytes = f->cmds.n;
    for (uint32_t o = 0; o < f->cmds.n; o += ((const Cmd *)(f->cmds.p + o))->len) S.last_cmds++;
    g_old = g_prev; g_prev = g_cur; g_cur = g_rec;
    for (int s = 0; s < NFR; s++) if (s != g_cur && s != g_prev && s != g_old) { g_rec = s; break; }   // the old k-2's slot
    frame_clear(&g_fr[g_rec]);
    if (g_rcs_ok) { EnterCriticalSection(&g_rcs); rmap_rebuild(); LeaveCriticalSection(&g_rcs); }
    frame_snapshot_pre(&g_fr[g_rec], g_rec);
    if (g_prev >= 0) match_frames(&g_fr[g_cur], &g_fr[g_prev]);
    log_stats();
    g_done_at_1 = 0;
    if (!interp_active()) { S.real_presents++; return 0; }
    if (g_prev < 0 || !g_fr[g_cur].ok || !g_fr[g_prev].nd || (g_fr[g_cur].offscreen && !g_offscreen)) {   // nothing to lerp from / not replayable: show the real frame now
        g_done_at_1 = 1; S.real_presents++; return 0;
    }
    return 1;
}

void interp_pump(void) {
    if (!interp_active() || g_cur < 0 || g_prev < 0 || g_done_at_1) return;
    Frame *c = &g_fr[g_cur];
    if (!c->ok || c->tick_ms <= 0) return;
    double now = qpc_ms();
    if (!g_period_valid) { g_next_due = now; g_period_valid = 1; }
    if (now < g_next_due) return;
    double period = 1000.0 / (g_hz > 1 ? g_hz : 60);
    double ts = now;
    if (g_sync && g_gfx.vsync && g_vb_ok) ts = g_vb_phase + floor((now - g_vb_phase) / period) * period;   // the last vblank
    else if (g_sync && !g_gfx.vsync) {   // no vsync: the cadence slot (a late pump skips whole slots, stays on the grid)
        if (now - g_next_due >= period) g_next_due += floor((now - g_next_due) / period) * period;
        ts = g_next_due;
    }
    // the moment shown: one tick + the margin behind the sample time (the game records tick k 0.5–3.5 ms after its
    // nominal time — measured; with the margin the moment stays inside a recorded pair), on k-1 → k or k-2 → k-1
    double s = ts - c->tick_ms - g_margin;
    const Frame *p = &g_fr[g_prev], *o = g_old >= 0 ? &g_fr[g_old] : NULL;
    int ci = g_cur, pi = g_prev;
    double t0 = p->t_ms, t1 = c->t_ms, u_off = 0;
    if (s < p->t_ms && o && p->ok && o->nd && o->t_ms > 0) { ci = g_prev; pi = g_old; t0 = o->t_ms; t1 = p->t_ms; u_off = -1; }
    double span = t1 - t0 > 0.5 ? t1 - t0 : c->tick_ms;
    float alpha = (float)((s - t0) / span), raw = alpha + (float)u_off;
    if (alpha < 0) alpha = 0;
    if (alpha >= 1) { alpha = 1; if (ci == g_cur) g_done_at_1 = 1; }
    if (!replay_pair(ci, pi, alpha, alpha + (float)u_off)) return;
    S.presents++;
    g_trace[g_ntrace % TRACE_N].t = now; g_trace[g_ntrace % TRACE_N].alpha = alpha;
    g_trace[g_ntrace % TRACE_N].frame = (uint32_t)S.frames; g_trace[g_ntrace % TRACE_N].raw = raw;
    g_trace[g_ntrace % TRACE_N].st = t0 + (double)alpha * span;   // the moment shown
    uint32_t ti = g_ntrace++ % TRACE_N;
    if (shim9_present_now() == D3DERR_DEVICELOST) { g_lost = 1; interp_drop(); g_lost = 1; return; }
    double after = qpc_ms();
    g_trace[ti].after = after;
    if (after - now > period * 0.25) {   // waited for a vblank: lock the grid onto it (smoothed: DWM returns jitter)
        double pred = g_vb_phase + floor((after - g_vb_phase) / period + 0.5) * period, err = after - pred;
        if (!g_vb_ok || fabs(err) > period * 0.25) g_vb_phase = after;
        else g_vb_phase = pred + err * 0.1;
        g_vb_ok = 1;
    }
    // vsync: Present already waited for the refresh — aim just under one period ahead; else a fixed cadence
    g_next_due = g_gfx.vsync ? after + period * 0.5 : g_next_due + period;
    if (g_next_due < after - period) g_next_due = after;
}

void interp_sleep(uint32_t ms) {
    if (!interp_active() || g_cur < 0) { Sleep(ms); return; }
    double end = qpc_ms() + ms;
    for (;;) {
        interp_pump();
        double now = qpc_ms();
        if (now >= end) return;
        double wait = end - now;
        if (!g_done_at_1 && g_period_valid && g_next_due - now < wait) wait = g_next_due - now;
        if (wait >= 1.0) Sleep((DWORD)wait); else if (wait > 0) Sleep(0);
    }
}

// The tick's Sleep (0x47bfa7: `call [Sleep]`, 6 bytes) → `call sleep_thunk; nop`, so the wait between ticks presents
// replays on time (retail sleeps up to 5 ms there — most of a 165 Hz refresh).
#define VA_SLEEP_SITE 0x47bfa7u
static void WINAPI sleep_thunk(DWORD ms) { interp_sleep(ms); }
static int  g_clock_hooked;
static int  clock_pre(uint32_t *regs, void *u) { (void)regs; (void)u; interp_pump(); return 0; }
void interp_hook_loop(void) {
    if (g_clock_hooked) return;
    uintptr_t site = cs_unique_site(0x47be2fu);
    if (site && cs_add_c(site, clock_pre, NULL, NULL, -150)) g_clock_hooked = 1;
    static const uint8_t want[6] = { 0xff, 0x15, 0x58, 0x50, 0x51, 0x00 };
    uint8_t *p = (uint8_t *)VA_SLEEP_SITE;
    DWORD old;
    if (!memcmp(p, want, 6) && VirtualProtect(p, 6, PAGE_EXECUTE_READWRITE, &old)) {
        int32_t rel = (int32_t)((uintptr_t)sleep_thunk - (VA_SLEEP_SITE + 5));
        p[0] = 0xe8; memcpy(p + 1, &rel, 4); p[5] = 0x90;
        VirtualProtect(p, 6, old, &old);
        FlushInstructionCache(GetCurrentProcess(), p, 6);
    } else ml_log("[interp] tick Sleep site 0x%08x not as expected — not hooked", (unsigned)VA_SLEEP_SITE);
    ml_log("[interp] loop hooks: clock site %s, Sleep site 0x%08x", g_clock_hooked ? "ok" : "MISSING", (unsigned)VA_SLEEP_SITE);
}

// ── Lua ──
static int l_interp(lua_State *L) {
    lua_newtable(L);
#define N(k, v) (lua_pushnumber(L, (lua_Number)(v)), lua_setfield(L, -2, k))
    lua_pushboolean(L, interp_active()); lua_setfield(L, -2, "on");
    lua_pushboolean(L, g_irec_on); lua_setfield(L, -2, "recording");
    lua_pushboolean(L, g_census); lua_setfield(L, -2, "census");
    N("fps", g_fps); N("hz", g_hz); N("frames", S.frames); N("replays", S.replays); N("offscreen_frames", S.offscreen_frames); N("reshaped", S.reshaped); N("presents", S.presents);
    N("real_presents", S.real_presents); N("draws", S.last_draws); N("matched", S.last_matched);
    N("lerped", S.last_lerped); N("snapped", S.last_draws - S.last_matched); N("conflicts", S.conflicts);
    N("late", g_late_used); N("cmds", S.last_cmds); N("bytes", S.last_bytes); N("alpha", S.last_alpha);
    N("now", qpc_ms());
    N("ms_replay", S.replays ? S.ms_replay / (double)S.replays : 0.0); N("maxd", g_maxd);
    lua_newtable(L);
    for (int m = 0; m < M_NMETHODS; m++) if (S.notes[m]) N(method_name(m), S.notes[m]);
    lua_setfield(L, -2, "notes");
    if (g_cur >= 0) { N("t_ms", g_fr[g_cur].t_ms); N("tick_ms", g_fr[g_cur].tick_ms); lua_pushboolean(L, g_fr[g_cur].ok); lua_setfield(L, -2, "cur_ok"); }
#undef N
    return 1;
}
static int l_interp_set(lua_State *L) {
    luaL_checktype(L, 1, LUA_TTABLE);
    lua_getfield(L, 1, "fps");
    if (lua_isnumber(L, -1)) { g_fps = (int)lua_tointeger(L, -1); if (g_fps > 0 && g_fps <= 60) g_fps = 0; }
    else if (lua_isstring(L, -1) && !_stricmp(lua_tostring(L, -1), "auto")) g_fps = -1;
    lua_pop(L, 1);
    lua_getfield(L, 1, "census");
    if (!lua_isnil(L, -1)) g_census = lua_toboolean(L, -1);
    lua_pop(L, 1);
    lua_getfield(L, 1, "maxd");
    if (lua_isnumber(L, -1)) g_maxd = (float)lua_tonumber(L, -1);
    lua_pop(L, 1);
    lua_getfield(L, 1, "margin");
    if (lua_isnumber(L, -1)) g_margin = lua_tonumber(L, -1);
    lua_pop(L, 1);
    lua_getfield(L, 1, "sync");
    if (!lua_isnil(L, -1)) g_sync = lua_toboolean(L, -1);
    lua_pop(L, 1);
    lua_getfield(L, 1, "offscreen");
    if (!lua_isnil(L, -1)) g_offscreen = lua_toboolean(L, -1);
    lua_pop(L, 1);
    lua_getfield(L, 1, "twod");
    if (!lua_isnil(L, -1)) g_twod = lua_toboolean(L, -1);
    lua_pop(L, 1);
    update_on();
    ml_log("[interp] set: fps %d census %d maxd %.2f 2d %d -> recording %d active %d (%.0f Hz)", g_fps, g_census,
           (double)g_maxd, g_twod, g_irec_on, interp_active(), g_hz);
    lua_pushboolean(L, 1);
    return 1;
}
// interp_replay(alpha [, path [, which]]) — replay frame k at α and present it now (+ a shot of that present)
static int l_interp_replay(lua_State *L) {
    float a = (float)luaL_checknumber(L, 1);
    const char *path = luaL_optstring(L, 2, NULL);
    int which = (int)luaL_optinteger(L, 3, 1);
    if (a >= 0 && !replay(a)) { lua_pushnil(L); lua_pushstring(L, "no frame pair to replay"); return 2; }   // α < 0: as is
    if (path) shim9_queue_shot(path, which);
    S.presents++;
    lua_pushboolean(L, shim9_present_now() == D3D_OK);
    return 1;
}
// interp_draws([which = "cur"|"prev"]) — the frame's draws: {kind, rhw, pos, nv, match, lerp, sig, ax, ay, az, tex}
static int l_interp_draws(lua_State *L) {
    const char *w = luaL_optstring(L, 1, "cur");
    int slot = !strcmp(w, "prev") ? g_prev : g_cur;
    lua_newtable(L);
    if (slot < 0) return 1;
    const Frame *f = &g_fr[slot];
    static const char *const K[] = { "DP", "DIP", "DPUP", "DIPUP" };
    for (int i = 0; i < f->nd; i++) {
        const Draw *d = &f->d[i];
        lua_newtable(L);
        lua_pushstring(L, K[d->kind & 3]); lua_setfield(L, -2, "kind");
        lua_pushboolean(L, d->rhw); lua_setfield(L, -2, "rhw");
        lua_pushboolean(L, d->pos); lua_setfield(L, -2, "pos");
        lua_pushnumber(L, d->nv); lua_setfield(L, -2, "nv");
        lua_pushnumber(L, d->match); lua_setfield(L, -2, "match");
        lua_pushnumber(L, d->lerp); lua_setfield(L, -2, "lerp");
        lua_pushnumber(L, d->sig); lua_setfield(L, -2, "sig");
        lua_pushnumber(L, d->a[0]); lua_setfield(L, -2, "ax");
        lua_pushnumber(L, d->a[1]); lua_setfield(L, -2, "ay");
        lua_pushnumber(L, d->a[2]); lua_setfield(L, -2, "az");
        lua_pushnumber(L, d->xf); lua_setfield(L, -2, "xf");
        lua_pushnumber(L, d->stride); lua_setfield(L, -2, "stride");
        if (d->pos && (d->kind == DK_DPUP || d->kind == DK_DIPUP)) {      // UP vertices: every float of the first 24
            const uint8_t *v = cmd_blob((const Cmd *)(f->cmds.p + d->off), (int)d->data);
            lua_newtable(L);
            int nf = (int)(d->stride / 4); if (nf > 9) nf = 9;
            for (uint32_t k = 0; v && k < d->nv && k < 24; k++) {
                const float *p = (const float *)(v + (size_t)(d->v0 + k) * d->stride);
                lua_newtable(L);
                for (int j = 0; j < nf; j++) { lua_pushnumber(L, p[j]); lua_rawseti(L, -2, j + 1); }
                lua_rawseti(L, -2, (int)k + 1);
            }
            lua_setfield(L, -2, "verts");
            const Xf *x = &f->x[d->xf];
            lua_newtable(L);
            for (int j = 0; j < 16; j++) { lua_pushnumber(L, x->w[j]); lua_rawseti(L, -2, j + 1); }
            lua_setfield(L, -2, "world");
        }
        lua_rawseti(L, -2, i + 1);
    }
    return 1;
}
// interp_cmds() — frame k's target / copy / texture / draw calls in order: {m, a = {args…}} (pre = its start target)
static int l_interp_cmds(lua_State *L) {
    lua_newtable(L);
    if (g_cur < 0) return 1;
    const Frame *f = &g_fr[g_cur];
    int n = 0;
    for (int pass = 0; pass < 2; pass++) {
        const Buf *b = pass ? &f->cmds : &f->pre;
        for (uint32_t o = 0; o < b->n;) {
            const Cmd *c = (const Cmd *)(b->p + o); o += c->len;
            const uint32_t *a = cmd_args(c);
            int draw = c->m >= M_DrawPrimitive && c->m <= M_DrawIndexedPrimitiveUP;
            int want = c->m == M_SetRenderTarget || (pass && (draw || c->m == M_Clear || c->m == M_StretchRect || c->m == M_ColorFill ||
                       c->m == M_UpdateSurface || c->m == M_UpdateTexture || (c->m == M_SetTexture && a[0] == 0)));
            if (!want) continue;
            lua_newtable(L);
            lua_pushinteger(L, c->m); lua_setfield(L, -2, "m");
            lua_pushboolean(L, !pass); lua_setfield(L, -2, "pre");
            lua_newtable(L);
            for (int i = 0; i < c->n && i < 6; i++) { lua_pushnumber(L, cmd_kinds(c)[i] == IR_BLOB ? -1.0 : (double)a[i]); lua_rawseti(L, -2, i + 1); }
            lua_setfield(L, -2, "a");
            if (c->m == M_DrawPrimitiveUP && a[3] == 32 && cmd_blob(c, 2)) {   // FVF 0x1c4: x y z rhw, diffuse, specular, u v
                const uint8_t *v = cmd_blob(c, 2);
                char txt[400]; int tn = 0;
                for (int i = 0; i < 4 && tn < 340; i++) {
                    const float *f4 = (const float *)(v + i * 32);
                    tn += _snprintf(txt + tn, sizeof txt - (size_t)tn, "(%.1f %.1f %08x %.3f %.3f) ", f4[0], f4[1],
                                    *(const uint32_t *)(v + i * 32 + 16), f4[6], f4[7]);
                }
                lua_pushlstring(L, txt, (size_t)tn); lua_setfield(L, -2, "v");
            }
            lua_rawseti(L, -2, ++n);
        }
    }
    return 1;
}
// interp_passes() — frame k's render passes in order: {rt, main, cleared, draws}
static int l_interp_passes(lua_State *L) {
    lua_newtable(L);
    if (g_cur < 0) return 1;
    const Frame *f = &g_fr[g_cur];
    Pass ps;
    pass_begin(&ps, f);
    int n = 0, draws = 0, open = 0;
    uint32_t rt = ps.rt;
    for (uint32_t o = 0;; ) {
        const Cmd *c = o < f->cmds.n ? (const Cmd *)(f->cmds.p + o) : NULL;
        int sw = !c || (c->m == M_SetRenderTarget && cmd_args(c)[0] == 0 && cmd_args(c)[1] != rt);
        if (sw && (open || draws)) {
            lua_newtable(L);
            lua_pushnumber(L, rt); lua_setfield(L, -2, "rt");
            lua_pushboolean(L, rt == ps.main_rt); lua_setfield(L, -2, "main");
            int cl = 0; for (int i = 0; i < ps.nclr; i++) if (ps.clr[i] == rt) cl = 1;
            lua_pushboolean(L, cl); lua_setfield(L, -2, "cleared");
            lua_pushinteger(L, draws); lua_setfield(L, -2, "draws");
            lua_rawseti(L, -2, ++n);
            draws = 0; open = 0;
        }
        if (!c) break;
        o += c->len;
        pass_cmd(&ps, c);
        rt = ps.rt;
        if (c->m >= M_DrawPrimitive && c->m <= M_DrawIndexedPrimitiveUP) { draws++; open = 1; }
    }
    return 1;
}
// interp_trace([n]) — the last n (≤ 1024) replay presents, oldest first: {t (ms, QPC), alpha, frame}
static int l_interp_trace(lua_State *L) {
    uint32_t n = (uint32_t)luaL_optinteger(L, 1, 256);
    if (n > TRACE_N) n = TRACE_N;
    if (n > g_ntrace) n = g_ntrace;
    lua_newtable(L);
    for (uint32_t i = 0; i < n; i++) {
        uint32_t k = (g_ntrace - n + i) % TRACE_N;
        lua_newtable(L);
        lua_pushnumber(L, g_trace[k].t); lua_setfield(L, -2, "t");
        lua_pushnumber(L, g_trace[k].alpha); lua_setfield(L, -2, "alpha");
        lua_pushnumber(L, g_trace[k].frame); lua_setfield(L, -2, "frame");
        lua_pushnumber(L, g_trace[k].raw); lua_setfield(L, -2, "raw");
        lua_pushnumber(L, g_trace[k].after); lua_setfield(L, -2, "after");
        lua_pushnumber(L, g_trace[k].st); lua_setfield(L, -2, "st");
        lua_rawseti(L, -2, (int)i + 1);
    }
    return 1;
}
// interp_view(fn | nil) — fn(alpha) -> ex, ey, ez, tx, ty, tz (or nothing) per replay: that eye / target replaces the
// VIEW of every draw that used retail's house view (0x73de29c) in the frame.  One callback (the camera binding's).
static int l_interp_view(lua_State *L) {
    if (g_late_ref != LUA_NOREF && g_lateL) { luaL_unref(g_lateL, LUA_REGISTRYINDEX, g_late_ref); g_late_ref = LUA_NOREF; }
    if (lua_isfunction(L, 1)) { lua_pushvalue(L, 1); g_late_ref = luaL_ref(L, LUA_REGISTRYINDEX); g_lateL = L; }
    lua_pushboolean(L, 1);
    return 1;
}
// interp_ticklate([n]) — the last n recorded frames' render time − nominal tick time (ms), oldest first
static int l_interp_ticklate(lua_State *L) {
    uint32_t n = (uint32_t)luaL_optinteger(L, 1, 256);
    if (n > TRACE_N) n = TRACE_N;
    if (n > g_nlate) n = g_nlate;
    lua_newtable(L);
    for (uint32_t i = 0; i < n; i++) { lua_pushnumber(L, g_late_tick[(g_nlate - n + i) % TRACE_N]); lua_rawseti(L, -2, (int)i + 1); }
    return 1;
}
void interp_push_lua(lua_State *L) {
    lua_pushcfunction(L, l_interp_ticklate); lua_setfield(L, -2, "interp_ticklate");
    lua_pushcfunction(L, l_interp_view);   lua_setfield(L, -2, "interp_view");
    lua_pushcfunction(L, l_interp_trace);  lua_setfield(L, -2, "interp_trace");
    lua_pushcfunction(L, l_interp_draws);  lua_setfield(L, -2, "interp_draws");
    lua_pushcfunction(L, l_interp_passes); lua_setfield(L, -2, "interp_passes");
    lua_pushcfunction(L, l_interp_cmds);   lua_setfield(L, -2, "interp_cmds");
    lua_pushcfunction(L, l_interp);        lua_setfield(L, -2, "interp");
    lua_pushcfunction(L, l_interp_set);    lua_setfield(L, -2, "interp_set");
    lua_pushcfunction(L, l_interp_replay); lua_setfield(L, -2, "interp_replay");
}
