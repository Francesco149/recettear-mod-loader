// core/d3d8_wrap.h — the D3D8 passthrough wrapper (factory + device).
//
// S1: every method forwards to the real interface (generated thunks, tools/gen_d3d8_fwd.py); the
// hand-written ones are lifetime (QI/AddRef/Release/GetDirect3D), CreateDevice (logs the present
// params), Present (frame count + back-buffer screenshots) and Reset (logged).  S3: with
// backend=d3d9 the wrapped factory is d3d8to9's, over the D3D9 shim (d3d9_shim.h); this layer stays on top.
#ifndef RML_D3D8_WRAP_H
#define RML_D3D8_WRAP_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

struct IDirect3D8;
struct IDirect3D8 *d3dw_wrap_factory(struct IDirect3D8 *real);   // takes the real ref; returns the wrapper

// Engine thread: write the back buffer of the NEXT Present to `path` (24-bit BMP).  which: 0 = the output
// (what the user sees), 1 = the game buffer (render-scale resolution; d3d9 backend, else = 0).  0 = refused
// (no device yet / a shot already pending).
int      d3dw_request_shot(const char *path, int which);
int      d3dw_shot_pending(void);
uint32_t d3dw_presents(void);       // Present calls since the device was created
void    *d3dw_real_device(void);    // the real IDirect3DDevice8* (NULL before CreateDevice)

#ifdef __cplusplus
}
#endif

#endif
