// core/d3d9_shim.c — the D3D9 shim under d3d8to9.  See d3d9_shim.h.
#define CINTERFACE
#define COBJMACROS
#include <windows.h>
#include <d3d9.h>
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>

#include "d3d9_shim.h"
#include "gfx.h"
#include "overlay.h"
#include "loader_internal.h"
#include "interp.h"
#include "pace.h"

typedef struct WrapD3D9 { const IDirect3D9Vtbl *lpVtbl; IDirect3D9 *real; } WrapD3D9;

#define MAX_STEPS 3
typedef struct WrapDev9 {
    const IDirect3DDevice9Vtbl *lpVtbl;
    IDirect3DDevice9 *real;
    WrapD3D9 *d3d;
    IDirect3DSurface9 *game;              // the game's "back buffer" (game_w × game_h)
    IDirect3DSurface9 *depth;             // its depth buffer
    IDirect3DSurface9 *step[MAX_STEPS];   // downsample chain (each half the previous), last ≥ picture size
    int nstep;
    D3DFORMAT fmt, dfmt;
    HWND hwnd;
} WrapDev9;

static HRESULT STDMETHODCALLTYPE my_IDirect3D9_QueryInterface(IDirect3D9 *, REFIID, void **);
static ULONG   STDMETHODCALLTYPE my_IDirect3D9_AddRef(IDirect3D9 *);
static ULONG   STDMETHODCALLTYPE my_IDirect3D9_Release(IDirect3D9 *);
static HRESULT STDMETHODCALLTYPE my_IDirect3D9_CreateDevice(IDirect3D9 *, UINT, D3DDEVTYPE, HWND, DWORD,
                                                            D3DPRESENT_PARAMETERS *, IDirect3DDevice9 **);
static HRESULT STDMETHODCALLTYPE my_IDirect3DDevice9_QueryInterface(IDirect3DDevice9 *, REFIID, void **);
static ULONG   STDMETHODCALLTYPE my_IDirect3DDevice9_AddRef(IDirect3DDevice9 *);
static ULONG   STDMETHODCALLTYPE my_IDirect3DDevice9_Release(IDirect3DDevice9 *);
static HRESULT STDMETHODCALLTYPE my_IDirect3DDevice9_GetDirect3D(IDirect3DDevice9 *, IDirect3D9 **);
static HRESULT STDMETHODCALLTYPE my_IDirect3DDevice9_Present(IDirect3DDevice9 *, const RECT *, const RECT *, HWND,
                                                             const RGNDATA *);
static HRESULT STDMETHODCALLTYPE my_IDirect3DDevice9_Reset(IDirect3DDevice9 *, D3DPRESENT_PARAMETERS *);
static HRESULT STDMETHODCALLTYPE my_IDirect3DDevice9_GetBackBuffer(IDirect3DDevice9 *, UINT, UINT, D3DBACKBUFFER_TYPE,
                                                                   IDirect3DSurface9 **);
static HRESULT STDMETHODCALLTYPE my_IDirect3DDevice9_TestCooperativeLevel(IDirect3DDevice9 *);

#include "d3d9_fwd.h"   // generated: fwd_* thunks + g_IDirect3D9_vt / g_IDirect3DDevice9_vt

static WrapDev9 *g_dev9;
static char g_shot[MAX_PATH];
static int  g_shot_which;
static int  g_fake_lost;      // test: 1 = the next Present reports DEVICELOST, 2 = lost until the game Resets
static uint32_t g_resets;

void     shim9_fake_lost(void) { if (g_dev9 && !g_fake_lost) g_fake_lost = 1; }
unsigned int shim9_resets(void) { return g_resets; }

int   shim9_active(void)      { return g_dev9 != NULL; }
void *shim9_real_device(void) { return g_dev9 ? (void *)g_dev9->real : NULL; }
void  shim9_queue_shot(const char *path, int which) {
    _snprintf(g_shot, MAX_PATH, "%s", path); g_shot[MAX_PATH - 1] = 0; g_shot_which = which;
}

// ── factory ──────────────────────────────────────────────────────────────────
IDirect3D9 *shim9_wrap_factory(IDirect3D9 *real) {
    if (!real) return NULL;
    WrapD3D9 *w = (WrapD3D9 *)calloc(1, sizeof *w);
    if (!w) return real;
    w->lpVtbl = &g_IDirect3D9_vt;
    w->real = real;
    return (IDirect3D9 *)w;
}
static HRESULT STDMETHODCALLTYPE my_IDirect3D9_QueryInterface(IDirect3D9 *This, REFIID iid, void **out) {
    WrapD3D9 *w = (WrapD3D9 *)This;
    if (!out) return E_POINTER;
    if (IsEqualGUID(iid, &IID_IUnknown) || IsEqualGUID(iid, &IID_IDirect3D9)) {
        IDirect3D9_AddRef(w->real); *out = This; return S_OK;
    }
    return IDirect3D9_QueryInterface(w->real, iid, out);
}
static ULONG STDMETHODCALLTYPE my_IDirect3D9_AddRef(IDirect3D9 *This) { return IDirect3D9_AddRef(((WrapD3D9 *)This)->real); }
static ULONG STDMETHODCALLTYPE my_IDirect3D9_Release(IDirect3D9 *This) {
    WrapD3D9 *w = (WrapD3D9 *)This;
    ULONG n = IDirect3D9_Release(w->real);
    if (n == 0) free(w);
    return n;
}

// The real present params: the OUTPUT swap chain (no auto depth: ours is game-sized).  `pp` (d3d8to9's
// converted copy of the game's) gets the depth format we really use, so d3d8to9's z-bias math sees it.
static void build_real_pp(const D3DPRESENT_PARAMETERS *pp, D3DPRESENT_PARAMETERS *r, HWND hwnd) {
    *r = *pp;
    r->BackBufferWidth = (UINT)g_gfx.out_w;
    r->BackBufferHeight = (UINT)g_gfx.out_h;
    r->BackBufferCount = 1;
    r->BackBufferFormat = D3DFMT_X8R8G8B8;
    r->MultiSampleType = D3DMULTISAMPLE_NONE;
    r->MultiSampleQuality = 0;
    r->SwapEffect = D3DSWAPEFFECT_DISCARD;
    if (!r->hDeviceWindow) r->hDeviceWindow = hwnd;
    r->Windowed = g_gfx.display != GFX_EXCLUSIVE;
    r->EnableAutoDepthStencil = FALSE;
    r->AutoDepthStencilFormat = D3DFMT_UNKNOWN;
    r->Flags &= ~(DWORD)(D3DPRESENTFLAG_DISCARD_DEPTHSTENCIL | D3DPRESENTFLAG_LOCKABLE_BACKBUFFER);
    r->FullScreen_RefreshRateInHz = r->Windowed ? 0 : (UINT)g_gfx.refresh;
    r->PresentationInterval = g_gfx.vsync ? D3DPRESENT_INTERVAL_ONE : D3DPRESENT_INTERVAL_IMMEDIATE;
}

static void release_surfaces(WrapDev9 *d) {
    if (d->game) { IDirect3DSurface9_Release(d->game); d->game = NULL; }
    if (d->depth) { IDirect3DSurface9_Release(d->depth); d->depth = NULL; }
    for (int i = 0; i < d->nstep; i++) if (d->step[i]) { IDirect3DSurface9_Release(d->step[i]); d->step[i] = NULL; }
    d->nstep = 0;
}

static int create_surfaces(WrapDev9 *d) {
    HRESULT hr = IDirect3DDevice9_CreateRenderTarget(d->real, (UINT)g_gfx.game_w, (UINT)g_gfx.game_h, d->fmt,
                                                     D3DMULTISAMPLE_NONE, 0, FALSE, &d->game, NULL);
    if (FAILED(hr)) { ml_log("[d3d9] game target %dx%d failed 0x%08lx", g_gfx.game_w, g_gfx.game_h, (unsigned long)hr); return 0; }
    hr = IDirect3DDevice9_CreateDepthStencilSurface(d->real, (UINT)g_gfx.game_w, (UINT)g_gfx.game_h, d->dfmt,
                                                    D3DMULTISAMPLE_NONE, 0, FALSE, &d->depth, NULL);
    if (FAILED(hr)) { ml_log("[d3d9] depth %dx%d fmt %d failed 0x%08lx", g_gfx.game_w, g_gfx.game_h, (int)d->dfmt, (unsigned long)hr); return 0; }
    int w = g_gfx.game_w, h = g_gfx.game_h;
    d->nstep = 0;
    while (w > 2 * g_gfx.base_w && d->nstep < MAX_STEPS) {   // 2× bilinear = a box filter; deeper ratios step down
        w /= 2; h /= 2;
        hr = IDirect3DDevice9_CreateRenderTarget(d->real, (UINT)w, (UINT)h, d->fmt, D3DMULTISAMPLE_NONE, 0, FALSE,
                                                 &d->step[d->nstep], NULL);
        if (FAILED(hr)) { d->step[d->nstep] = NULL; break; }
        d->nstep++;
    }
    IDirect3DDevice9_SetRenderTarget(d->real, 0, d->game);   // also resets the viewport to the full target
    IDirect3DDevice9_SetDepthStencilSurface(d->real, d->depth);
    return 1;
}

static D3DFORMAT pick_depth(IDirect3D9 *d3d, UINT adapter, D3DDEVTYPE type, D3DFORMAT want) {
    static const D3DFORMAT TRY[] = { D3DFMT_D24S8, D3DFMT_D24X8, D3DFMT_D16 };
    if (!g_gfx.depth24) return want ? want : D3DFMT_D16;
    for (unsigned i = 0; i < sizeof TRY / sizeof TRY[0]; i++)
        if (SUCCEEDED(IDirect3D9_CheckDeviceFormat(d3d, adapter, type, D3DFMT_X8R8G8B8, D3DUSAGE_DEPTHSTENCIL,
                                                   D3DRTYPE_SURFACE, TRY[i])) &&
            SUCCEEDED(IDirect3D9_CheckDepthStencilMatch(d3d, adapter, type, D3DFMT_X8R8G8B8, D3DFMT_X8R8G8B8, TRY[i])))
            return TRY[i];
    return D3DFMT_D16;
}

static HRESULT STDMETHODCALLTYPE my_IDirect3D9_CreateDevice(IDirect3D9 *This, UINT adapter, D3DDEVTYPE type, HWND hwnd,
                                                            DWORD flags, D3DPRESENT_PARAMETERS *pp, IDirect3DDevice9 **out) {
    WrapD3D9 *w = (WrapD3D9 *)This;
    if (!pp || !out) return D3DERR_INVALIDCALL;
    D3DFORMAT dfmt = pick_depth(w->real, adapter, type, pp->EnableAutoDepthStencil ? pp->AutoDepthStencilFormat : D3DFMT_D16);
    D3DPRESENT_PARAMETERS r;
    build_real_pp(pp, &r, hwnd);
    IDirect3DDevice9 *real = NULL;
    HRESULT hr = IDirect3D9_CreateDevice(w->real, adapter, type, hwnd, flags, &r, &real);
    ml_log("[d3d9] CreateDevice out %ux%u windowed=%d interval=0x%x refresh=%u game %dx%d depth %d flags 0x%lx -> 0x%08lx",
           r.BackBufferWidth, r.BackBufferHeight, r.Windowed, r.PresentationInterval, r.FullScreen_RefreshRateInHz,
           g_gfx.game_w, g_gfx.game_h, (int)dfmt, (unsigned long)flags, (unsigned long)hr);
    if (FAILED(hr) || !real) { *out = NULL; return hr; }
    WrapDev9 *d = (WrapDev9 *)calloc(1, sizeof *d);
    if (!d) { *out = real; return hr; }
    d->lpVtbl = &g_IDirect3DDevice9_vt;
    d->real = real;
    d->d3d = w;
    d->fmt = D3DFMT_X8R8G8B8;
    d->dfmt = dfmt;
    d->hwnd = r.hDeviceWindow ? r.hDeviceWindow : hwnd;
    if (!create_surfaces(d)) {   // can't own the back buffer: hand the plain device over (no scale / letterbox)
        release_surfaces(d);
        free(d);
        ml_log("[d3d9] shim surfaces failed — plain device");
        *out = real;
        return hr;
    }
    pp->AutoDepthStencilFormat = dfmt;
    pp->EnableAutoDepthStencil = TRUE;
    g_dev9 = d;
    if (g_gfx.overlay) overlay_attach(real, d->hwnd);
    interp_device(real);
    pace_device(1);
    ml_log("[d3d9] shim device: game target %dx%d + depth %d, %d downsample step(s)", g_gfx.game_w, g_gfx.game_h,
           (int)dfmt, d->nstep);
    *out = (IDirect3DDevice9 *)d;
    return hr;
}

// ── device ───────────────────────────────────────────────────────────────────
static HRESULT STDMETHODCALLTYPE my_IDirect3DDevice9_QueryInterface(IDirect3DDevice9 *This, REFIID iid, void **out) {
    WrapDev9 *d = (WrapDev9 *)This;
    if (!out) return E_POINTER;
    if (IsEqualGUID(iid, &IID_IUnknown) || IsEqualGUID(iid, &IID_IDirect3DDevice9)) {
        IDirect3DDevice9_AddRef(d->real); *out = This; return S_OK;
    }
    return IDirect3DDevice9_QueryInterface(d->real, iid, out);
}
static ULONG STDMETHODCALLTYPE my_IDirect3DDevice9_AddRef(IDirect3DDevice9 *This) {
    return IDirect3DDevice9_AddRef(((WrapDev9 *)This)->real);
}
static ULONG STDMETHODCALLTYPE my_IDirect3DDevice9_Release(IDirect3DDevice9 *This) {
    WrapDev9 *d = (WrapDev9 *)This;
    // Our surfaces (and the overlay's buffers) may keep the real device alive past the game's last Release; the
    // game releases its device only at exit, so that leak is the process's to clean up.
    ULONG n = IDirect3DDevice9_Release(d->real);
    if (n == 0) { if (g_dev9 == d) g_dev9 = NULL; free(d); }
    return n;
}
static HRESULT STDMETHODCALLTYPE my_IDirect3DDevice9_GetDirect3D(IDirect3DDevice9 *This, IDirect3D9 **out) {
    WrapDev9 *d = (WrapDev9 *)This;
    if (!out) return D3DERR_INVALIDCALL;
    IDirect3D9 *real = NULL;
    HRESULT hr = IDirect3DDevice9_GetDirect3D(d->real, &real);
    if (FAILED(hr)) return hr;
    *out = (real == d->d3d->real) ? (IDirect3D9 *)d->d3d : real;
    return hr;
}
static HRESULT STDMETHODCALLTYPE my_IDirect3DDevice9_GetBackBuffer(IDirect3DDevice9 *This, UINT chain, UINT i,
                                                                   D3DBACKBUFFER_TYPE type, IDirect3DSurface9 **out) {
    WrapDev9 *d = (WrapDev9 *)This;
    if (!out) return D3DERR_INVALIDCALL;
    if (chain == 0 && i == 0 && d->game) { IDirect3DSurface9_AddRef(d->game); *out = d->game; return D3D_OK; }
    return IDirect3DDevice9_GetBackBuffer(d->real, chain, i, type, out);
}

static void shot_surface(WrapDev9 *d, IDirect3DSurface9 *src, const char *path) {
    D3DSURFACE_DESC desc;
    IDirect3DSurface9 *sys = NULL;
    D3DLOCKED_RECT lr;
    IDirect3DSurface9_GetDesc(src, &desc);
    if (FAILED(IDirect3DDevice9_CreateOffscreenPlainSurface(d->real, desc.Width, desc.Height, desc.Format,
                                                            D3DPOOL_SYSTEMMEM, &sys, NULL))) { ml_log("[shot] sysmem surface failed"); return; }
    if (SUCCEEDED(IDirect3DDevice9_GetRenderTargetData(d->real, src, sys)) &&
        SUCCEEDED(IDirect3DSurface9_LockRect(sys, &lr, NULL, D3DLOCK_READONLY))) {
        if (shot_write_bmp(path, lr.pBits, lr.Pitch, desc.Width, desc.Height, (int)desc.Format))
            ml_log("[shot] %ux%u -> %s", desc.Width, desc.Height, path);
        IDirect3DSurface9_UnlockRect(sys);
    } else ml_log("[shot] GetRenderTargetData failed");
    IDirect3DSurface9_Release(sys);
}

// The output: the game target filtered down into the real back buffer (+ overlay, shots), presented.
static HRESULT present_out(WrapDev9 *d, HWND wnd, const RGNDATA *dirty) {
    IDirect3DSurface9 *bb = NULL, *rt = NULL, *ds = NULL;
    if (SUCCEEDED(IDirect3DDevice9_GetBackBuffer(d->real, 0, 0, D3DBACKBUFFER_TYPE_MONO, &bb))) {
        if (g_shot[0] && g_shot_which == 1) { shot_surface(d, d->game, g_shot); g_shot[0] = 0; }
        IDirect3DSurface9 *s = d->game;
        for (int i = 0; i < d->nstep; i++) {
            IDirect3DDevice9_StretchRect(d->real, s, NULL, d->step[i], NULL, D3DTEXF_LINEAR);
            s = d->step[i];
        }
        if (g_gfx.off_x || g_gfx.off_y) IDirect3DDevice9_ColorFill(d->real, bb, NULL, D3DCOLOR_XRGB(0, 0, 0));
        RECT to = { g_gfx.off_x, g_gfx.off_y, g_gfx.off_x + g_gfx.base_w, g_gfx.off_y + g_gfx.base_h };
        IDirect3DDevice9_StretchRect(d->real, s, NULL, bb, &to, s == d->game && g_gfx.scale == 1 ? D3DTEXF_POINT : D3DTEXF_LINEAR);
        if (overlay_visible()) {
            D3DVIEWPORT9 vp;
            IDirect3DDevice9_GetViewport(d->real, &vp);
            IDirect3DDevice9_GetRenderTarget(d->real, 0, &rt);
            IDirect3DDevice9_GetDepthStencilSurface(d->real, &ds);
            IDirect3DDevice9_SetRenderTarget(d->real, 0, bb);
            IDirect3DDevice9_SetDepthStencilSurface(d->real, NULL);
            if (SUCCEEDED(IDirect3DDevice9_BeginScene(d->real))) {
                overlay_render();
                IDirect3DDevice9_EndScene(d->real);
            }
            IDirect3DDevice9_SetRenderTarget(d->real, 0, rt ? rt : d->game);
            IDirect3DDevice9_SetDepthStencilSurface(d->real, ds);
            IDirect3DDevice9_SetViewport(d->real, &vp);
            if (rt) IDirect3DSurface9_Release(rt);
            if (ds) IDirect3DSurface9_Release(ds);
        }
        if (g_shot[0]) { shot_surface(d, bb, g_shot); g_shot[0] = 0; }
        IDirect3DSurface9_Release(bb);
    }
    return IDirect3DDevice9_Present(d->real, NULL, NULL, wnd, dirty);
}

// interp.c: the game's picture (what the game's back buffer is); replays draw only into this
void *shim9_game_target(void) { return g_dev9 ? (void *)g_dev9->game : NULL; }

// interp.c: present what the game target holds now (a replayed frame)
long shim9_present_now(void) {
    WrapDev9 *d = g_dev9;
    if (!d || !d->game) return D3DERR_INVALIDCALL;
    if (g_fake_lost) return D3DERR_DEVICELOST;
    return present_out(d, d->hwnd, NULL);
}

static HRESULT STDMETHODCALLTYPE my_IDirect3DDevice9_Present(IDirect3DDevice9 *This, const RECT *src, const RECT *dst,
                                                             HWND wnd, const RGNDATA *dirty) {
    WrapDev9 *d = (WrapDev9 *)This;
    if (g_fake_lost) { g_fake_lost = 2; return D3DERR_DEVICELOST; }
    if (!d->game) return IDirect3DDevice9_Present(d->real, src, dst, wnd, dirty);
    if (interp_device_lost()) return D3DERR_DEVICELOST;   // a replay's Present saw the loss first
    if (interp_game_present()) return D3D_OK;             // frame k recorded: replays present it (core/interp.h)
    if (pace_skip_present()) return D3D_OK;               // capped below 60: this tick isn't shown (core/pace.h)
    LARGE_INTEGER f, c0, c1;
    QueryPerformanceFrequency(&f); QueryPerformanceCounter(&c0);
    HRESULT hr = present_out(d, wnd, dirty);
    QueryPerformanceCounter(&c1);
    pace_present_done((double)(c1.QuadPart - c0.QuadPart) * 1000.0 / (double)f.QuadPart);
    return hr;
}

static HRESULT STDMETHODCALLTYPE my_IDirect3DDevice9_TestCooperativeLevel(IDirect3DDevice9 *This) {
    WrapDev9 *d = (WrapDev9 *)This;
    if (g_fake_lost == 2) return D3DERR_DEVICENOTRESET;
    return IDirect3DDevice9_TestCooperativeLevel(d->real);
}

static HRESULT STDMETHODCALLTYPE my_IDirect3DDevice9_Reset(IDirect3DDevice9 *This, D3DPRESENT_PARAMETERS *pp) {
    WrapDev9 *d = (WrapDev9 *)This;
    if (!pp) return D3DERR_INVALIDCALL;
    g_fake_lost = 0;
    g_resets++;
    interp_drop();   // held frames keep default-pool RTs alive: Reset would fail
    overlay_lost();
    release_surfaces(d);
    D3DPRESENT_PARAMETERS r;
    build_real_pp(pp, &r, d->hwnd);
    HRESULT hr = IDirect3DDevice9_Reset(d->real, &r);
    ml_log("[d3d9] Reset out %ux%u windowed=%d -> 0x%08lx", r.BackBufferWidth, r.BackBufferHeight, r.Windowed,
           (unsigned long)hr);
    if (SUCCEEDED(hr)) {
        if (!create_surfaces(d)) ml_log("[d3d9] Reset: shim surfaces failed — the game draws to nothing");
        pp->AutoDepthStencilFormat = d->dfmt;
        pp->EnableAutoDepthStencil = TRUE;
        overlay_restored();
    }
    return hr;
}

// ── bitmap writer ────────────────────────────────────────────────────────────
int shot_write_bmp(const char *path, const void *bits, int pitch, unsigned w, unsigned h, int fmt) {
    if (fmt != D3DFMT_X8R8G8B8 && fmt != D3DFMT_A8R8G8B8 && fmt != D3DFMT_R5G6B5 && fmt != D3DFMT_X1R5G5B5) {
        ml_log("[shot] format %d unsupported", fmt); return 0;
    }
    unsigned stride = (w * 3 + 3) & ~3u;
    FILE *f = fopen(path, "wb");
    if (!f) { ml_log("[shot] cannot write %s", path); return 0; }
    BITMAPFILEHEADER fh = { 0 };
    BITMAPINFOHEADER ih = { 0 };
    fh.bfType = 0x4d42; fh.bfOffBits = sizeof fh + sizeof ih; fh.bfSize = fh.bfOffBits + stride * h;
    ih.biSize = sizeof ih; ih.biWidth = (LONG)w; ih.biHeight = (LONG)h; ih.biPlanes = 1; ih.biBitCount = 24;
    fwrite(&fh, sizeof fh, 1, f); fwrite(&ih, sizeof ih, 1, f);
    unsigned char *row = (unsigned char *)calloc(1, stride);
    for (unsigned y = h; y-- > 0;) {
        const unsigned char *s = (const unsigned char *)bits + (size_t)y * (size_t)pitch;
        for (unsigned x = 0; x < w; x++) {
            unsigned b, g, r;
            if (fmt == D3DFMT_R5G6B5) {
                unsigned v = ((const unsigned short *)s)[x];
                r = (v >> 11) * 255 / 31; g = ((v >> 5) & 63) * 255 / 63; b = (v & 31) * 255 / 31;
            } else if (fmt == D3DFMT_X1R5G5B5) {
                unsigned v = ((const unsigned short *)s)[x];
                r = ((v >> 10) & 31) * 255 / 31; g = ((v >> 5) & 31) * 255 / 31; b = (v & 31) * 255 / 31;
            } else { b = s[x * 4]; g = s[x * 4 + 1]; r = s[x * 4 + 2]; }
            row[x * 3] = (unsigned char)b; row[x * 3 + 1] = (unsigned char)g; row[x * 3 + 2] = (unsigned char)r;
        }
        fwrite(row, stride, 1, f);
    }
    free(row);
    fclose(f);
    return 1;
}
