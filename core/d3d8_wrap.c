// core/d3d8_wrap.c — the D3D8 passthrough wrapper (factory + device).  See d3d8_wrap.h.
//
// Skeleton from ../openrecet/tools/trace_studio_v3/proxy/d3d8_proxy.c (capture stripped).  Only the
// factory and the device are wrapped; resources (textures, surfaces, buffers) come back unwrapped.
#define CINTERFACE
#define COBJMACROS
#include <windows.h>
#include <d3d8.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "d3d8_wrap.h"
#include "loader_internal.h"
#include "executor.h"
#include "gfx.h"
#include "d3d9_shim.h"
#include "wide.h"
#include "assets.h"
#include "bootui.h"

typedef struct WrapD3D { const IDirect3D8Vtbl       *lpVtbl; IDirect3D8       *real; } WrapD3D;
typedef struct WrapDev { const IDirect3DDevice8Vtbl *lpVtbl; IDirect3DDevice8 *real; WrapD3D *d3d; } WrapDev;

static HRESULT STDMETHODCALLTYPE my_IDirect3D8_QueryInterface(IDirect3D8 *, REFIID, void **);
static ULONG   STDMETHODCALLTYPE my_IDirect3D8_AddRef(IDirect3D8 *);
static ULONG   STDMETHODCALLTYPE my_IDirect3D8_Release(IDirect3D8 *);
static HRESULT STDMETHODCALLTYPE my_IDirect3D8_CreateDevice(IDirect3D8 *, UINT, D3DDEVTYPE, HWND, DWORD,
                                                            D3DPRESENT_PARAMETERS *, IDirect3DDevice8 **);
static HRESULT STDMETHODCALLTYPE my_IDirect3DDevice8_QueryInterface(IDirect3DDevice8 *, REFIID, void **);
static ULONG   STDMETHODCALLTYPE my_IDirect3DDevice8_AddRef(IDirect3DDevice8 *);
static ULONG   STDMETHODCALLTYPE my_IDirect3DDevice8_Release(IDirect3DDevice8 *);
static HRESULT STDMETHODCALLTYPE my_IDirect3DDevice8_GetDirect3D(IDirect3DDevice8 *, IDirect3D8 **);
static HRESULT STDMETHODCALLTYPE my_IDirect3DDevice8_Present(IDirect3DDevice8 *, const RECT *, const RECT *, HWND,
                                                             const RGNDATA *);
static HRESULT STDMETHODCALLTYPE my_IDirect3DDevice8_Reset(IDirect3DDevice8 *, D3DPRESENT_PARAMETERS *);
static HRESULT STDMETHODCALLTYPE my_IDirect3DDevice8_SetVertexShader(IDirect3DDevice8 *, DWORD);
static HRESULT STDMETHODCALLTYPE my_IDirect3DDevice8_SetRenderTarget(IDirect3DDevice8 *, IDirect3DSurface8 *, IDirect3DSurface8 *);
static HRESULT STDMETHODCALLTYPE my_IDirect3DDevice8_SetTexture(IDirect3DDevice8 *, DWORD, IDirect3DBaseTexture8 *);
static HRESULT STDMETHODCALLTYPE my_IDirect3DDevice8_DrawPrimitive(IDirect3DDevice8 *, D3DPRIMITIVETYPE, UINT, UINT);
static HRESULT STDMETHODCALLTYPE my_IDirect3DDevice8_DrawIndexedPrimitive(IDirect3DDevice8 *, D3DPRIMITIVETYPE, UINT, UINT, UINT, UINT);
static HRESULT STDMETHODCALLTYPE my_IDirect3DDevice8_DrawPrimitiveUP(IDirect3DDevice8 *, D3DPRIMITIVETYPE, UINT, CONST void *, UINT);
static HRESULT STDMETHODCALLTYPE my_IDirect3DDevice8_DrawIndexedPrimitiveUP(IDirect3DDevice8 *, D3DPRIMITIVETYPE, UINT, UINT, UINT,
                                                                           CONST void *, D3DFORMAT, CONST void *, UINT);
static HRESULT STDMETHODCALLTYPE my_IDirect3DDevice8_CreateTexture(IDirect3DDevice8 *, UINT, UINT, UINT, DWORD, D3DFORMAT, D3DPOOL,
                                                                  IDirect3DTexture8 **);
static HRESULT STDMETHODCALLTYPE my_IDirect3DDevice8_BeginScene(IDirect3DDevice8 *);

#include "d3d8_fwd.h"   // generated: fwd_* thunks + g_IDirect3D8_vt / g_IDirect3DDevice8_vt

static WrapDev *g_dev;               // the one device the game creates
static volatile uint32_t g_presents;
static char g_shot_path[MAX_PATH];   // non-empty = a shot is pending (engine thread only)
static int  g_shot_which;            // 0 output, 1 game buffer (d3d9 backend; d3d8: the same surface)

// ── factory ──────────────────────────────────────────────────────────────────
IDirect3D8 *d3dw_wrap_factory(IDirect3D8 *real) {
    if (!real) return NULL;
    WrapD3D *w = (WrapD3D *)calloc(1, sizeof *w);
    if (!w) return real;   // out of memory: hand the game the real factory (works, just unwrapped)
    w->lpVtbl = &g_IDirect3D8_vt;
    w->real = real;
    return (IDirect3D8 *)w;
}
static HRESULT STDMETHODCALLTYPE my_IDirect3D8_QueryInterface(IDirect3D8 *This, REFIID iid, void **out) {
    WrapD3D *w = (WrapD3D *)This;
    if (!out) return E_POINTER;
    if (IsEqualGUID(iid, &IID_IUnknown) || IsEqualGUID(iid, &IID_IDirect3D8)) {
        IDirect3D8_AddRef(w->real); *out = This; return S_OK;
    }
    return IDirect3D8_QueryInterface(w->real, iid, out);
}
static ULONG STDMETHODCALLTYPE my_IDirect3D8_AddRef(IDirect3D8 *This) { return IDirect3D8_AddRef(((WrapD3D *)This)->real); }
static ULONG STDMETHODCALLTYPE my_IDirect3D8_Release(IDirect3D8 *This) {
    WrapD3D *w = (WrapD3D *)This;
    ULONG n = IDirect3D8_Release(w->real);
    if (n == 0) free(w);   // the device holds its own real-factory ref, so this is truly the last one
    return n;
}
static HRESULT STDMETHODCALLTYPE my_IDirect3D8_CreateDevice(IDirect3D8 *This, UINT adapter, D3DDEVTYPE type, HWND hwnd,
                                                            DWORD flags, D3DPRESENT_PARAMETERS *pp, IDirect3DDevice8 **out) {
    WrapD3D *w = (WrapD3D *)This;
    if (pp)
        ml_log("[d3d] CreateDevice adapter=%u type=%d hwnd=%p flags=0x%lx bb=%ux%u fmt=%d n=%u swap=%d windowed=%d "
               "autodepth=%d depthfmt=%d interval=0x%x",
               adapter, (int)type, (void *)hwnd, (unsigned long)flags, pp->BackBufferWidth, pp->BackBufferHeight,
               (int)pp->BackBufferFormat, pp->BackBufferCount, (int)pp->SwapEffect, pp->Windowed,
               pp->EnableAutoDepthStencil, (int)pp->AutoDepthStencilFormat, pp->FullScreen_PresentationInterval);
    gfx_fix_pp8(pp);
    IDirect3DDevice8 *real = NULL;
    HRESULT hr = IDirect3D8_CreateDevice(w->real, adapter, type, hwnd, flags, pp, &real);
    ml_log("[d3d] CreateDevice -> 0x%08lx", (unsigned long)hr);
    if (FAILED(hr) || !real) { if (out) *out = NULL; return hr; }
    WrapDev *d = (WrapDev *)calloc(1, sizeof *d);
    if (!d) { *out = real; return hr; }
    d->lpVtbl = &g_IDirect3DDevice8_vt;
    d->real = real;
    d->d3d = w;
    g_dev = d;
    g_presents = 0;
    wide_set_target((uint32_t)g_gfx.game_w, (uint32_t)g_gfx.game_h);
    *out = (IDirect3DDevice8 *)d;
    bootui_device(real);     // the loading screen moves from GDI to the device (until the game's first BeginScene)
    exec_device_created();   // mods init now: main thread, window + device exist, before any scene init
    return hr;
}

// ── device ───────────────────────────────────────────────────────────────────
static HRESULT STDMETHODCALLTYPE my_IDirect3DDevice8_QueryInterface(IDirect3DDevice8 *This, REFIID iid, void **out) {
    WrapDev *d = (WrapDev *)This;
    if (!out) return E_POINTER;
    if (IsEqualGUID(iid, &IID_IUnknown) || IsEqualGUID(iid, &IID_IDirect3DDevice8)) {
        IDirect3DDevice8_AddRef(d->real); *out = This; return S_OK;
    }
    return IDirect3DDevice8_QueryInterface(d->real, iid, out);
}
static ULONG STDMETHODCALLTYPE my_IDirect3DDevice8_AddRef(IDirect3DDevice8 *This) {
    return IDirect3DDevice8_AddRef(((WrapDev *)This)->real);
}
static ULONG STDMETHODCALLTYPE my_IDirect3DDevice8_Release(IDirect3DDevice8 *This) {
    WrapDev *d = (WrapDev *)This;
    ULONG n = IDirect3DDevice8_Release(d->real);
    if (n == 0) { if (g_dev == d) g_dev = NULL; free(d); }
    return n;
}
static HRESULT STDMETHODCALLTYPE my_IDirect3DDevice8_GetDirect3D(IDirect3DDevice8 *This, IDirect3D8 **out) {
    WrapDev *d = (WrapDev *)This;
    if (!out) return D3DERR_INVALIDCALL;
    IDirect3D8 *real = NULL;
    HRESULT hr = IDirect3DDevice8_GetDirect3D(d->real, &real);   // AddRefs the real factory
    if (FAILED(hr)) return hr;
    *out = (real == d->d3d->real) ? (IDirect3D8 *)d->d3d : real; // hand back our wrapper (same ref)
    return hr;
}

// Back buffer → 24-bit bottom-up BMP.  The default back buffer is not lockable, so copy it into a
// system-memory image surface first (CopyRects works across pools in D3D8).
static void write_shot(WrapDev *d, const char *path) {
    IDirect3DSurface8 *bb = NULL, *img = NULL;
    D3DSURFACE_DESC desc;
    D3DLOCKED_RECT lr;
    if (FAILED(IDirect3DDevice8_GetBackBuffer(d->real, 0, D3DBACKBUFFER_TYPE_MONO, &bb))) { ml_log("[shot] GetBackBuffer failed"); return; }
    IDirect3DSurface8_GetDesc(bb, &desc);
    if (desc.Format != D3DFMT_X8R8G8B8 && desc.Format != D3DFMT_A8R8G8B8 && desc.Format != D3DFMT_R5G6B5 &&
        desc.Format != D3DFMT_X1R5G5B5) {
        ml_log("[shot] back-buffer format %d unsupported", (int)desc.Format); IDirect3DSurface8_Release(bb); return;
    }
    if (FAILED(IDirect3DDevice8_CreateImageSurface(d->real, desc.Width, desc.Height, desc.Format, &img))) {
        ml_log("[shot] CreateImageSurface failed"); IDirect3DSurface8_Release(bb); return;
    }
    if (FAILED(IDirect3DDevice8_CopyRects(d->real, bb, NULL, 0, img, NULL))) {
        ml_log("[shot] CopyRects failed"); goto out;
    }
    if (FAILED(IDirect3DSurface8_LockRect(img, &lr, NULL, D3DLOCK_READONLY))) { ml_log("[shot] LockRect failed"); goto out; }
    if (shot_write_bmp(path, lr.pBits, lr.Pitch, desc.Width, desc.Height, (int)desc.Format))
        ml_log("[shot] %ux%u -> %s (present %u)", desc.Width, desc.Height, path, (unsigned)g_presents);
    IDirect3DSurface8_UnlockRect(img);
out:
    if (img) IDirect3DSurface8_Release(img);
    IDirect3DSurface8_Release(bb);
}

static HRESULT STDMETHODCALLTYPE my_IDirect3DDevice8_Present(IDirect3DDevice8 *This, const RECT *src, const RECT *dst,
                                                             HWND wnd, const RGNDATA *dirty) {
    WrapDev *d = (WrapDev *)This;
    exec_on_present();
    if (g_shot_path[0]) {
        if (shim9_active()) shim9_queue_shot(g_shot_path, g_shot_which);   // taken inside the shim's Present
        else write_shot(d, g_shot_path);
        g_shot_path[0] = 0;
    }
    g_presents++;
    wide_frame();
    return IDirect3DDevice8_Present(d->real, src, dst, wnd, dirty);
}
static HRESULT STDMETHODCALLTYPE my_IDirect3DDevice8_Reset(IDirect3DDevice8 *This, D3DPRESENT_PARAMETERS *pp) {
    gfx_apply_pending();   // mod.gfx.apply: the new geometry lands here, inside retail's own Reset path
    gfx_fix_pp8(pp);
    HRESULT hr = IDirect3DDevice8_Reset(((WrapDev *)This)->real, pp);
    wide_set_target((uint32_t)g_gfx.game_w, (uint32_t)g_gfx.game_h);
    ml_log("[d3d] Reset %ux%u windowed=%d -> 0x%08lx", pp ? pp->BackBufferWidth : 0, pp ? pp->BackBufferHeight : 0,
           pp ? pp->Windowed : -1, (unsigned long)hr);
    return hr;
}

// ── widescreen plumbing (core/wide.h): state tracking + RHW remap; plain forwards when the picture is 4:3 ──
static UINT prim_verts(D3DPRIMITIVETYPE t, UINT n) {
    switch (t) {
    case D3DPT_POINTLIST: return n;
    case D3DPT_LINELIST: return 2 * n;
    case D3DPT_LINESTRIP: return n + 1;
    case D3DPT_TRIANGLELIST: return 3 * n;
    case D3DPT_TRIANGLESTRIP: case D3DPT_TRIANGLEFAN: return n + 2;
    default: return 0;
    }
}
static HRESULT STDMETHODCALLTYPE my_IDirect3DDevice8_SetVertexShader(IDirect3DDevice8 *This, DWORD h) {
    wide_set_fvf((uint32_t)h);
    return IDirect3DDevice8_SetVertexShader(((WrapDev *)This)->real, h);
}
static HRESULT STDMETHODCALLTYPE my_IDirect3DDevice8_SetRenderTarget(IDirect3DDevice8 *This, IDirect3DSurface8 *rt,
                                                                     IDirect3DSurface8 *zs) {
    HRESULT hr = IDirect3DDevice8_SetRenderTarget(((WrapDev *)This)->real, rt, zs);
    if (wide_active() && rt && SUCCEEDED(hr)) {
        D3DSURFACE_DESC sd;
        if (SUCCEEDED(IDirect3DSurface8_GetDesc(rt, &sd))) wide_set_target(sd.Width, sd.Height);
    }
    return hr;
}
static HRESULT STDMETHODCALLTYPE my_IDirect3DDevice8_SetTexture(IDirect3DDevice8 *This, DWORD stage, IDirect3DBaseTexture8 *t) {
    if (stage == 0 && wide_active()) {
        D3DSURFACE_DESC sd; int rt = 0; UINT w = 0, h = 0;
        if (t && IDirect3DBaseTexture8_GetType(t) == D3DRTYPE_TEXTURE &&
            SUCCEEDED(IDirect3DTexture8_GetLevelDesc((IDirect3DTexture8 *)t, 0, &sd))) {
            rt = (sd.Usage & D3DUSAGE_RENDERTARGET) != 0; w = sd.Width; h = sd.Height;
        }
        wide_set_texture(t, rt, w, h);
    }
    return IDirect3DDevice8_SetTexture(((WrapDev *)This)->real, stage, t);
}
static HRESULT STDMETHODCALLTYPE my_IDirect3DDevice8_DrawPrimitive(IDirect3DDevice8 *This, D3DPRIMITIVETYPE t, UINT start, UINT n) {
    wide_count_vb(0); wide_hist(0);
    return IDirect3DDevice8_DrawPrimitive(((WrapDev *)This)->real, t, start, n);
}
static HRESULT STDMETHODCALLTYPE my_IDirect3DDevice8_DrawIndexedPrimitive(IDirect3DDevice8 *This, D3DPRIMITIVETYPE t, UINT mn,
                                                                          UINT nv, UINT si, UINT n) {
    wide_count_vb(1); wide_hist(1);
    return IDirect3DDevice8_DrawIndexedPrimitive(((WrapDev *)This)->real, t, mn, nv, si, n);
}
static HRESULT STDMETHODCALLTYPE my_IDirect3DDevice8_DrawPrimitiveUP(IDirect3DDevice8 *This, D3DPRIMITIVETYPE t, UINT n,
                                                                     CONST void *v, UINT stride) {
    wide_hist(2);
    wide_strip_device(This);
    const void *w = wide_remap((int)t, n, v, prim_verts(t, n), stride);
    long r[8];
    IDirect3DDevice8 *real = ((WrapDev *)This)->real;
    if (w && wide_take_clear(r))
        IDirect3DDevice8_Clear(real, 2, (const D3DRECT *)r, D3DCLEAR_TARGET, 0xff000000, 1.0f, 0);
    UINT n2 = w ? wide_out_prims() : 0;
    HRESULT hr = IDirect3DDevice8_DrawPrimitiveUP(real, t, n2 ? n2 : n, w ? w : v, stride);
    void *st; int sp; uint32_t snp, sstride; const void *sv;
    if (w && wide_take_strip(&st, &sp, &snp, &sv, &sstride)) {   // outpainted side strips (widebg.h)
        IDirect3DBaseTexture8 *cur = NULL;
        DWORD au = 0, av = 0;
        IDirect3DDevice8_GetTexture(real, 0, &cur);
        IDirect3DDevice8_GetTextureStageState(real, 0, D3DTSS_ADDRESSU, &au);
        IDirect3DDevice8_GetTextureStageState(real, 0, D3DTSS_ADDRESSV, &av);
        IDirect3DDevice8_SetTextureStageState(real, 0, D3DTSS_ADDRESSU, D3DTADDRESS_CLAMP);
        IDirect3DDevice8_SetTextureStageState(real, 0, D3DTSS_ADDRESSV, D3DTADDRESS_CLAMP);
        do {
            IDirect3DDevice8_SetTexture(real, 0, (IDirect3DBaseTexture8 *)st);
            IDirect3DDevice8_DrawPrimitiveUP(real, (D3DPRIMITIVETYPE)sp, snp, sv, sstride);
        } while (wide_take_strip(&st, &sp, &snp, &sv, &sstride));
        IDirect3DDevice8_SetTexture(real, 0, cur);
        if (cur) IDirect3DBaseTexture8_Release(cur);
        IDirect3DDevice8_SetTextureStageState(real, 0, D3DTSS_ADDRESSU, au);
        IDirect3DDevice8_SetTextureStageState(real, 0, D3DTSS_ADDRESSV, av);
    }
    return hr;
}
static HRESULT STDMETHODCALLTYPE my_IDirect3DDevice8_DrawIndexedPrimitiveUP(IDirect3DDevice8 *This, D3DPRIMITIVETYPE t, UINT mn,
                                                                            UINT nv, UINT n, CONST void *idx, D3DFORMAT fmt,
                                                                            CONST void *v, UINT stride) {
    wide_hist(3);
    const void *w = wide_remap(0, n, v, mn + nv, stride);   // indexed: one group (the whole call)
    return IDirect3DDevice8_DrawIndexedPrimitiveUP(((WrapDev *)This)->real, t, mn, nv, n, idx, fmt, w ? w : v, stride);
}
// retail's scene RT texture 0x73de648 is created at 0x5cbc04 × 0x5cbc08 (= the 4:3 view): make it the real target size
static HRESULT STDMETHODCALLTYPE my_IDirect3DDevice8_CreateTexture(IDirect3DDevice8 *This, UINT w, UINT h, UINT lv, DWORD usage,
                                                                   D3DFORMAT fmt, D3DPOOL pool, IDirect3DTexture8 **out) {
    if (wide_active() && (usage & D3DUSAGE_RENDERTARGET) && w == (UINT)g_gfx.view_w && h == (UINT)g_gfx.game_h) {
        ml_log("[wide] RT texture %ux%u -> %dx%d", w, h, g_gfx.game_w, g_gfx.game_h);
        w = (UINT)g_gfx.game_w;
    }
    HRESULT hr = IDirect3DDevice8_CreateTexture(((WrapDev *)This)->real, w, h, lv, usage, fmt, pool, out);
    if (bootui_active()) bootui_pulse();   // the game is loading its first pictures: keep the loading screen alive
    if (SUCCEEDED(hr) && out) assets_forget(*out);   // a new texture at a freed one's address is not that file
    return hr;
}

static HRESULT STDMETHODCALLTYPE my_IDirect3DDevice8_BeginScene(IDirect3DDevice8 *This) {
    bootui_first_scene();                  // once: the loading screen ends where the game starts to draw
    return IDirect3DDevice8_BeginScene(((WrapDev *)This)->real);
}

int d3dw_request_shot(const char *path, int which) {
    if (!g_dev || !path || !*path || g_shot_path[0]) return 0;
    g_shot_which = which;
    _snprintf(g_shot_path, MAX_PATH, "%s", path);
    g_shot_path[MAX_PATH - 1] = 0;
    return 1;
}
int      d3dw_shot_pending(void) { return g_shot_path[0] != 0; }
uint32_t d3dw_presents(void)     { return g_presents; }
void    *d3dw_real_device(void)  { return g_dev ? (void *)g_dev->real : NULL; }
