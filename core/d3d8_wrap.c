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

#include "d3d8_fwd.h"   // generated: fwd_* thunks + g_IDirect3D8_vt / g_IDirect3DDevice8_vt

static WrapDev *g_dev;               // the one device the game creates
static volatile uint32_t g_presents;
static char g_shot_path[MAX_PATH];   // non-empty = a shot is pending (engine thread only)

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
    *out = (IDirect3DDevice8 *)d;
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
    {
        unsigned w = desc.Width, h = desc.Height, stride = (w * 3 + 3) & ~3u;
        FILE *f = fopen(path, "wb");
        if (!f) { ml_log("[shot] cannot write %s", path); IDirect3DSurface8_UnlockRect(img); goto out; }
        BITMAPFILEHEADER fh = { 0 };
        BITMAPINFOHEADER ih = { 0 };
        fh.bfType = 0x4d42; fh.bfOffBits = sizeof fh + sizeof ih; fh.bfSize = fh.bfOffBits + stride * h;
        ih.biSize = sizeof ih; ih.biWidth = (LONG)w; ih.biHeight = (LONG)h; ih.biPlanes = 1; ih.biBitCount = 24;
        fwrite(&fh, sizeof fh, 1, f); fwrite(&ih, sizeof ih, 1, f);
        unsigned char *row = (unsigned char *)calloc(1, stride);
        for (unsigned y = h; y-- > 0;) {
            const unsigned char *src = (const unsigned char *)lr.pBits + (size_t)y * lr.Pitch;
            for (unsigned x = 0; x < w; x++) {
                unsigned b, g, r;
                if (desc.Format == D3DFMT_R5G6B5) {
                    unsigned v = ((const unsigned short *)src)[x];
                    r = (v >> 11) * 255 / 31; g = ((v >> 5) & 63) * 255 / 63; b = (v & 31) * 255 / 31;
                } else if (desc.Format == D3DFMT_X1R5G5B5) {
                    unsigned v = ((const unsigned short *)src)[x];
                    r = ((v >> 10) & 31) * 255 / 31; g = ((v >> 5) & 31) * 255 / 31; b = (v & 31) * 255 / 31;
                } else { b = src[x * 4]; g = src[x * 4 + 1]; r = src[x * 4 + 2]; }
                row[x * 3] = (unsigned char)b; row[x * 3 + 1] = (unsigned char)g; row[x * 3 + 2] = (unsigned char)r;
            }
            fwrite(row, stride, 1, f);
        }
        free(row);
        fclose(f);
        ml_log("[shot] %ux%u -> %s (present %u)", w, h, path, (unsigned)g_presents);
    }
    IDirect3DSurface8_UnlockRect(img);
out:
    if (img) IDirect3DSurface8_Release(img);
    IDirect3DSurface8_Release(bb);
}

static HRESULT STDMETHODCALLTYPE my_IDirect3DDevice8_Present(IDirect3DDevice8 *This, const RECT *src, const RECT *dst,
                                                             HWND wnd, const RGNDATA *dirty) {
    WrapDev *d = (WrapDev *)This;
    exec_on_present();
    if (g_shot_path[0]) { write_shot(d, g_shot_path); g_shot_path[0] = 0; }
    g_presents++;
    return IDirect3DDevice8_Present(d->real, src, dst, wnd, dirty);
}
static HRESULT STDMETHODCALLTYPE my_IDirect3DDevice8_Reset(IDirect3DDevice8 *This, D3DPRESENT_PARAMETERS *pp) {
    HRESULT hr = IDirect3DDevice8_Reset(((WrapDev *)This)->real, pp);
    ml_log("[d3d] Reset %ux%u windowed=%d -> 0x%08lx", pp ? pp->BackBufferWidth : 0, pp ? pp->BackBufferHeight : 0,
           pp ? pp->Windowed : -1, (unsigned long)hr);
    return hr;
}

int d3dw_request_shot(const char *path) {
    if (!g_dev || !path || !*path || g_shot_path[0]) return 0;
    _snprintf(g_shot_path, MAX_PATH, "%s", path);
    g_shot_path[MAX_PATH - 1] = 0;
    return 1;
}
int      d3dw_shot_pending(void) { return g_shot_path[0] != 0; }
uint32_t d3dw_presents(void)     { return g_presents; }
void    *d3dw_real_device(void)  { return g_dev ? (void *)g_dev->real : NULL; }
