// core/input.h — the input layer: WndProc subclass (mouse, raw keys) + the pad-mask filter.
//
// Retail input = DirectInput8 keyboard + ≤4 pads, polled by 0x47b73c into the held mask
// 0x73dddd0 (u16, player 2 at +42), OR-accumulated by the poll and cleared after each render;
// sim_a 0x4536cb derives the edges (0x73dddd4 pressed, 0x73dddd6 auto-repeat) from it
// (openrecet engine-quirks §89).  No mouse.  The loader:
//   - subclasses the WndProc (hwnd 0x73dfc7c) for mouse move/buttons/wheel, raw mouse deltas while
//     captured, and per-frame key state for keys the game ignores;  `keepactive=1` (rml_loader.cfg)
//     hides deactivation so the game never pauses its loop (WM_ACTIVATE → 0x73dfca0);
//   - runs a pad filter on the poll's call site (post): real = the poll's mask; then
//     mask = (real & ~consume) | inject.  consume/inject are ONE-SHOT: they apply to the next poll
//     and reset, so a mod re-asserts them every tick it wants them (deterministic under lockstep).
//
// Lua `mod.input`:
//   key(vk) -> down?            pressed(vk) -> went down since the last frame
//   mouse() -> {x, y, dx, dy, buttons (1 L, 2 R, 4 M), wheel}   (dx/dy/wheel = this frame's)
//   capture(on)                 hide + confine the cursor, deltas from raw input
//   pad() -> real mask (last poll, pre-filter)     mask() -> the filtered mask the game got
//   consume(bits)  inject(bits) (next poll only)   PAD = { R=1, L=2, U=4, D=8, A=0x10, … }
//   gamepad() -> nil | {lx, ly, rx, ry, lt, rt, buttons, pressed, slot}  (XInput, API 1.18)   XPAD = { A=0x1000, … }
//   block(vk, on)  while that key is down, the bits retail's own bindings give it are cut at the same poll
#ifndef RML_INPUT_H
#define RML_INPUT_H

#include <stdint.h>
struct lua_State;

int  input_bringup(void);              // main thread, after the window exists: subclass + filter site
void input_frame_begin(void);          // the poll's post (once per game input tick): latch edges / deltas / wheel
void input_install_lua(struct lua_State *L);
void input_push_lua(struct lua_State *L);

uint16_t input_real_mask(void);
void     input_consume(uint16_t bits);
void     input_inject(uint16_t bits);
uintptr_t input_site(void);            // the poll's call site (lockstep replaces the poll there)
void *input_hwnd(void);

#endif
