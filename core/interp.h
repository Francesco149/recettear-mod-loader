// core/interp.h — high refresh (S10): interpolated presentation from the recorded D3D9 command stream.
//
// Retail's sim is a fixed 60 Hz tick and its render 0x4547ab mutates game state (fade counter 0x6a4999c, the fps
// counters, the glyph cache …), so a second retail render per tick is not render-only.  Instead the d3d9 shim
// RECORDS every state / draw call of each real frame (the generated thunks in obj/d3d9_fwd.h → irec_call), keeps
// the last two frames k-1 and k, matches k's draws to k-1's (signature: primitive, counts, stride / FVF, stage-0
// texture, VB / IB, render target; nearest anchor among equal signatures) and, on every display refresh between
// two game ticks, REPLAYS frame k into the game target with α = (now − T_k) / tick: matched draws get their
// WORLD / VIEW / PROJECTION lerped and their DrawPrimitiveUP world positions lerped (sprites, shadows, particles);
// pre-transformed 2D (XYZRHW) and unmatched draws snap.  The picture runs one tick behind the sim (the usual cost
// of interpolation).  Nothing in game memory is read or written by the replay: render-only by construction.
//
// rml_loader.cfg:
//   fps = 60 | auto | N     60 (default) = retail (one present per tick); auto = the monitor's refresh; N = that rate
//                           (≥ 61 turns interpolation on; backend=d3d9 only)
//   interp_census = 0|1     record + match + log stats while presenting retail's frames (no replay) — diagnostics
//   interp_maxd = 4.0       a matched draw whose anchor moved further than this (world units / tick) snaps
//   interp_2d = 0|1         also lerp matched pre-transformed 2D quads (menus sliding); default 0 = snap
//   interp_sync = 0|1       sample α on the vblank grid (vsync) / the cadence slot (no vsync); default 1 (S10.2)
//   interp_margin = 4       ms of extra delay: the shown moment = sample − tick − margin, over k-1 → k or k-2 → k-1
//
// Lua (mod.gfx):
//   interp() -> { on, census, fps, hz, frames, replays, presents, draws, matched, lerped, snapped, conflicts,
//                 notes = {method = count}, ms_replay, alpha }
//   interp_set{ fps = 0|N|"auto", census = bool, maxd = n, twod = bool, sync = bool, margin = ms }
//   interp_replay(alpha [, shot_path [, which]]) -> ok — replay frame k at α now and present it (+ a shot of that
//                 present, which 1 = game buffer); α < 0 = present the game target as it is (the real frame k)
#ifndef RML_INTERP_H
#define RML_INTERP_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// ── recorder entry points (the generated d3d9 thunks) ──
enum { IR_VAL = 0, IR_COM = 1, IR_BLOB = 2 };
typedef struct { uint32_t v; uint32_t kind; uint32_t size; } IrecArg;
#define IREC_V(x)    { (uint32_t)(uintptr_t)(x), IR_VAL, 0 }
#define IREC_F(x)    { irec_f2u(x), IR_VAL, 0 }
#define IREC_C(x)    { (uint32_t)(uintptr_t)(x), IR_COM, 0 }
#define IREC_B(x, n) { (uint32_t)(uintptr_t)(x), IR_BLOB, (x) ? (uint32_t)(n) : 0u }
static inline uint32_t irec_f2u(float f) { union { float f; uint32_t u; } c; c.f = f; return c.u; }

extern volatile int g_irec_on;
void     irec_call(int method, int n, const IrecArg *a);
void     irec_note(int method);
unsigned irec_vcount(unsigned prim_type, unsigned prims);

// ── shim integration (core/d3d9_shim.c) ──
void interp_bringup(void);                  // gfx bring-up: read the cfg
void interp_device(void *real9);            // the shim device exists (NULL = gone)
int  interp_game_present(void);             // the game's Present: 1 = swallowed (we present replays), 0 = present it
void interp_drop(void);                     // before Reset / on loss: release every held frame
void interp_lost(void);                     // a replay Present saw DEVICELOST
int  interp_device_lost(void);              // … and the game's next Present should say so
// d3d8to9: a resource is about to be written (Lock / LockRect without READONLY).  res9 = the D3D9 object.
void rml_res_lock(void *res9, int is_surface);

// ── loop integration (core/executor.c) ──
void interp_pump(void);                     // clock site pre: present a replay if one is due
void interp_tick_mark(void);                // render pre: the tick's nominal time (retail's clock globals)
int  interp_active(void);                   // replaying (fps > 60, device up)
void interp_sleep(uint32_t ms);             // the tick's Sleep (0x47bfa7), interp-aware
void interp_hook_loop(void);                // redirect the clock site (pump) + the tick's Sleep (once; on first use)

struct lua_State;
void interp_push_lua(struct lua_State *L);  // adds interp / interp_set / interp_replay to the table on top

#ifdef __cplusplus
}
#endif

#endif
