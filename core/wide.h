// core/wide.h — widescreen (S4): the game picture at any aspect ≥ 4:3 with retail's logic still seeing 4:3.
//
// Retail lays everything out for a 4:3 back buffer of 0x5cbc04 × 0x5cbc08 (2D: x and y scaled by w/640).  With
// `aspect=` wider than 4:3 the loader keeps those globals at the 4:3 size (view_w × game_h: retail's own logic,
// layout, RT math stay untouched) while the real render target is game_w × game_h:
//   * 3D: every PerspectiveFovRH 0x4a3ee8 call site that passes 4/3 gets the real aspect (Hor+: same vertical FOV);
//   * the scene RT texture 0x73de648 (created at 0x5cbc04/08, usage RT) is created at the real size;
//   * 2D: every pre-transformed (XYZRHW) draw into a game-sized target is remapped in the D3D8 wrapper on a copy of
//     the vertices (game memory untouched): full-width quads (fades, the RT composite, backgrounds) are stretched
//     to the full width, everything else is centred (+ HUD anchoring: wide.c);
//   * 3D→2D markers (0x490d29: world → 640×480 virtual) are widened around the centre so they stay on their actor.
// Render-only: the sim never sees any of it (rml det: tests/lockstep/env-wide.txt lists the render-state globals
// that differ between aspects).
#ifndef RML_WIDE_H
#define RML_WIDE_H
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

int  wide_active(void);                  // the real target is wider than retail's 4:3 view
void wide_install(void);                 // main thread, bring-up (after gfx geometry): the call-site hooks (always) + configure
void wide_configure(void);               // (re)compute from g_gfx: on/off, offsets (live aspect change: gfx_apply_pending)
void wide_set_opts(int fullbg, int hud, int clip);   // live: fullbg 0 auto 1 pillar 2 cover 3 stretch; hud 0..100; < 0 = keep
int  wide_fullbg(void);
int  wide_hud(void);
int  wide_parse_fullbg(const char *s);   // -1 unknown

// D3D8 wrapper plumbing (core/d3d8_wrap.c)
void wide_set_fvf(uint32_t fvf);
void wide_set_target(uint32_t w, uint32_t h);   // the current render target's size (SetRenderTarget / device create)
void wide_set_texture(void *tex8, int is_rt, uint32_t w, uint32_t h);   // stage 0
// RHW draws: returns a remapped copy of `verts` (n vertices, stride bytes) or NULL = draw the original
const void *wide_remap(int prim, uint32_t nprim, const void *verts, uint32_t n, uint32_t stride);
uint32_t wide_out_prims(void);   // after wide_remap: the primitive count of the returned buffer if it differs, else 0
// side strips (widebg.h): the device retail draws with (for D3D8 textures, before wide_remap), then after the picture's
// draw each queued strip: bind tex (stage 0, clamped), draw nprim prims of prim from verts; 0 = none left
void wide_strip_device(void *dev8);
int  wide_take_strip(void **tex, int *prim, uint32_t *nprim, const void **verts, uint32_t *stride);
// the previous frame's remapped 2D quads (virtual 640×480 coords before the remap; act: C centred, S stretched,
// L / R anchored); clipped-away quads are left out
typedef struct { const void *tex; const char *path; int kind; char act; float x0, y0, x1, y1; } wide_draw_t;
int  wide_draws(const wide_draw_t **out);
void wide_force(char side);            // 'L' / 'R' / 'C': every non-full quad drawn from now on takes this side; 0 = the table again
void wide_reload_rules(void);          // re-read rml_hud.txt (or the built-in table)
// after wide_remap: a pillarboxed full-screen picture is in this draw → clear these rects (x1 y1 x2 y2 ×2) first
int  wide_take_clear(long rects[8]);
void wide_count_vb(int indexed);
void wide_hist(int kind);              // 0 DP, 1 DIP, 2 DPUP, 3 DIPUP       // census: RHW draws from vertex buffers (not remapped)
void wide_frame(void);                   // per present: census log

#ifdef __cplusplus
}
#endif
#endif
