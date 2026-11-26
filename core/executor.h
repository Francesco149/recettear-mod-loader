// core/executor.h — the main-thread executor.
//
// Gets mod code onto the ENGINE thread.  Recettear: the loader comes up ON the main thread (first
// Direct3DCreate8), so bring-up installs ONE observer hook on the render function `0x4547ab` (one call
// per rendered frame: 60 Hz while the game runs; none while it is paused/unfocused) after checking its
// code bytes.  Each frame drains a job queue + runs on_frame callbacks.  All Lua runs on this one thread (loader invariant #1).
//
// Lua surface (every mod's `mod` table):
//   mod.on_frame(fn)  -- fn() every rendered frame, on the main thread
//   mod.main(fn)      -- run fn() once at the next frame (fire-and-forget)
//
// Mod init (init.lua / RmlModInit) also runs at the first frame.  If the tick hook can't be armed
// (unknown edition / bytes mismatch) the mods init immediately on the bring-up thread (still the main
// thread) and on_frame never fires.
#ifndef RML_EXECUTOR_H
#define RML_EXECUTOR_H

#include <stdint.h>
#include "rml_mod_api.h"   // RmlJobFn, RmlModInitFn
struct lua_State;

#ifdef __cplusplus
extern "C" {
#endif

void exec_init(struct lua_State *L);          // bind the Lua state + init the queue (call in lh_init)
void exec_push_main(struct lua_State *L);      // push the mod.main closure
enum { EXEC_EV_FRAME, EXEC_EV_RENDER_PRE, EXEC_EV_RENDER_POST, EXEC_EV_TICK, EXEC_EV_PRESENT, EXEC_EV_N };
void exec_push_on_frame(struct lua_State *L);  // push the mod.on_frame closure
void exec_push_on_ev(struct lua_State *L, int ev);  // mod.on_tick / mod.on_present
void exec_push_on_render(struct lua_State *L); // mod.on_render(pre, post)
void exec_on_ev_c(int ev, RmlJobFn fn, void *user); // native: any event list
void exec_on_present(void);
void exec_device_created(void);                // CreateDevice returned (main thread): run the deferred mod inits                    // d3d8_wrap Present (engine thread)
uint32_t exec_tick(void);                      // sim_a calls since armed (game ticks)

void exec_defer_mod(const char *name, const char *dir, const char *init_path);  // Lua mod init at the first frame
void exec_defer_native(const char *name, RmlModInitFn init);    // native RmlModInit at the first frame
void exec_defer_fn(void (*fn)(void));          // a bare C fn on the engine thread at the first frame
void exec_run_deferred_inline(void);           // fallback: run deferred inits now, on the caller thread

void exec_enqueue_c(RmlJobFn fn, void *user);   // run fn(user) once at the next frame (thread-safe)
void exec_on_frame_c(RmlJobFn fn, void *user);  // run fn(user) every tick (register on the main thread)

int      exec_bringup(void);  // MAIN THREAD (bring-up): verify + hook the tick; 1 = armed
int      exec_armed(void);    // 1 once the tick hook is installed
uint32_t exec_frame(void);    // ticks since armed
uint32_t exec_main_tid(void); // the engine/main thread id (set at bring-up)
uint32_t *exec_main_tid_ptr(void); // &g_main_tid — the typed-hook gate thunk compares against it (hooks.c)

void exec_on_safepoint(void);   // MAIN THREAD drain — the tick hook (or a test) calls this

#ifdef __cplusplus
}
#endif

#endif
