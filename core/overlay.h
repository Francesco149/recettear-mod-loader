// core/overlay.h — the ImGui dev overlay (DX9 backend; backend=d3d9 only).  F10 toggles it.
//
// Everything runs on the engine thread: the WndProc subclass (input.c) feeds ImGui, the shim's Present draws it
// on the real back buffer after the game picture is placed (native output resolution, not render-scaled).
// While it is visible and ImGui wants the keyboard, the pad filter consumes the game's whole mask.
#ifndef RML_OVERLAY_H
#define RML_OVERLAY_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

struct IDirect3DDevice9;
void overlay_attach(struct IDirect3DDevice9 *dev, void *hwnd);   // the shim's device is up (ImGui inits lazily)
void overlay_detach(void);
void overlay_lost(void);       // before Reset: drop default-pool objects
void overlay_restored(void);   // after a successful Reset
int  overlay_visible(void);
int  overlay_show(int on);    // 1 / 0 = show / hide (mod.ui.show), -1 = query; → visible
void overlay_render(void);     // inside BeginScene/EndScene, real back buffer bound
int  overlay_wants_keys(void);
void overlay_stats(double *out6);   // ms means over the last second: build, mods' Lua, draw; builds/s, draws/s; present interval ms
// From the WndProc subclass: 1 = the message is the overlay's (don't pass it to the game).
int  overlay_wndproc(void *hwnd, unsigned msg, uintptr_t wp, intptr_t lp);

#ifdef __cplusplus
}
#endif

#endif
