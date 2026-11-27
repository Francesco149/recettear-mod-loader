// core/d3d9_shim.h — the D3D9 side of backend=d3d9: wraps IDirect3D9 + IDirect3DDevice9 under d3d8to9.
//
//   game (D3D8) → d3d8_wrap (factory/device: mods, shots) → d3d8to9 (vendored) → THIS → the real d3d9
//
// The shim owns the presentation: the real swap chain is the OUTPUT (window client / fullscreen mode,
// g_gfx.out_*); the game draws into our own render target of the GAME size (g_gfx.game_*, = 4:3 picture ×
// render scale) + our depth buffer (D24S8 unless depth=retail).  GetBackBuffer hands the game that target, so
// every SetRenderTarget(back buffer) of retail lands there.  At Present: halve-and-filter down to the picture
// size (bilinear StretchRect; one 2× step at a time), place it pillar/letterboxed in the real back buffer,
// draw the dev overlay on top (native resolution), present.  Reset releases our default-pool surfaces first
// (retail's device-lost path, ENGINE-MAP "device lost") and rebuilds them after.
#ifndef RML_D3D9_SHIM_H
#define RML_D3D9_SHIM_H

#ifdef __cplusplus
extern "C" {
#endif

struct IDirect3D9;
struct IDirect3D9 *shim9_wrap_factory(struct IDirect3D9 *real);   // takes the real ref

int   shim9_active(void);                       // a shim device exists
void *shim9_real_device(void);                  // the real IDirect3DDevice9*
// Engine thread: write a 24-bit BMP at the next Present.  which 0 = the output (what the user sees, incl. the
// overlay), 1 = the game buffer (full render-scale resolution).
void  shim9_queue_shot(const char *path, int which);

// Test: make the device look lost (Present → DEVICELOST, TestCooperativeLevel → DEVICENOTRESET until the game
// Resets), so retail's own lost-device path runs (free RTs → Reset → reload).  resets = Reset calls seen.
void          shim9_fake_lost(void);
unsigned int  shim9_resets(void);

// core/interp.c: present the game target as it is now (a replayed frame) through the output path -> HRESULT
long  shim9_present_now(void);
void *shim9_game_target(void);                 // the game picture's surface (replays draw only into it)

// Bitmap writer shared with the d3d8 path (d3d8_wrap.c): D3DFMT X8R8G8B8 / A8R8G8B8 / R5G6B5 / X1R5G5B5.
int   shot_write_bmp(const char *path, const void *bits, int pitch, unsigned w, unsigned h, int d3dfmt);

#ifdef __cplusplus
}
#endif

#endif
