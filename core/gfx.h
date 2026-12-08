// core/gfx.h — the graphics settings + their application to retail (window, game-size globals, present params).
//
// rml_loader.cfg keys (all optional; absent = retail behaviour):
//   backend = d3d9 | d3d8      d3d9 (default): the game's D3D8 → vendored d3d8to9 → our D3D9 shim (d3d9_shim.h)
//                              → the system d3d9 (or `chain9=`).  d3d8: thin passthrough to the system d3d8 (or
//                              `chain=`); no render scale / overlay / letterbox (the escape hatch).
//   display = retail | windowed | borderless | exclusive
//   width, height              the OUTPUT size (window client / fullscreen mode).  0 = retail's (recet.ini
//                              `screen`; borderless: the monitor; exclusive: the desktop mode)
//   scale   = 1..4             render scale (d3d9): the game renders at base × scale, filtered down at Present
//   vsync   = retail | on | off   retail = windowed immediate / fullscreen interval one
//   refresh = Hz               exclusive only; 0 = the adapter default
//   depth   = d24s8 | retail   d3d9: the game's depth buffer format (retail asks for D16)
//   menubar = 0|1              keep retail's window menu (windowed; default 0 = stripped)
//   overlay = 0|1              the ImGui dev overlay (d3d9; toggled with F10; default 1 = available, hidden)
//   aspect  = 4:3 | fill | W:H | float   the picture's aspect (default 4:3 = retail); fill = the output's.  Clamped
//                              to 4:3 .. 4:1; wider than 4:3 = widescreen (core/wide.h)
//   fullbg  = auto | pillar | cover | stretch   widescreen: full-screen 2D pictures (title / event / menu backgrounds).
//                              auto (default) = the HUD table's per-picture choice (cover / stretch / extend), else
//                              pillarbox (centred at 4:3, black margins); pillar = every picture pillarboxed (table
//                              ignored); cover = every picture zoomed to the full width, rows cropped evenly, except
//                              the table's per-picture choices (C = keep it as a picture, e.g. the pause art); stretch =
//                              every picture stretched.  Fades, solid fills and the scene RT always stretch
//
// Geometry: base = the largest rect of the picture aspect in the output, centred (pillar/letterbox); game buffer
// = base × scale.  The game's back-buffer size globals 0x5cbc04/08 are set to view_w × game_h — the 4:3 part
// (= the game buffer when the aspect is 4:3): retail scales its 2D by w/640 and sizes its full-screen RT texture
// 0x73de648 from them, so the whole frame follows (ENGINE-MAP "Projection / 2D"); wider pictures: core/wide.h.
#ifndef RML_GFX_H
#define RML_GFX_H

#ifdef __cplusplus
extern "C" {
#endif

enum { GFX_RETAIL = 0, GFX_WINDOWED, GFX_BORDERLESS, GFX_EXCLUSIVE };

typedef struct GfxCfg {
    int backend;              // 8 | 9 (the one actually running)
    int display;              // GFX_*: the effective mode (retail resolved to windowed / exclusive)
    int out_w, out_h;         // the real back buffer / window client
    int base_w, base_h;       // the 4:3 game picture at 1×, placed at (off_x, off_y) in the output
    int off_x, off_y;
    int scale;                // 1..4 (always 1 on d3d8)
    int game_w, game_h;       // the game's buffer = base × scale
    int view_w;               // retail's 4:3 view width (= 0x5cbc04; 0x5cbc08 = game_h); == game_w at 4:3
    float aspect;             // the picture aspect (game_w / game_h)
    int vsync;                // 0 / 1 (resolved)
    int refresh;              // exclusive Hz (0 = default)
    int depth24;              // d3d9: D24S8 depth
    int menubar;
    int overlay;
    int retail_w, retail_h;   // retail's own choice (the ini) before we touched it
    int retail_windowed;
} GfxCfg;

extern GfxCfg g_gfx;

// Main thread, inside the first Direct3DCreate8 (window exists, device not yet created): read the cfg, pick the
// backend's settings, resize/restyle the window, write the game-size globals.  `backend9` = the d3d9 path is up.
void gfx_window_bringup(int backend9);
// After the loader's bring-up (code hashes verified, lockstep known): frame interpolation + pacing.
void gfx_bringup_late(void);

// The game's (D3D8) present params, in place, at CreateDevice and Reset: game-buffer size; on d3d8 also the
// window mode / interval / refresh (on d3d9 the shim builds the real params from g_gfx).
void gfx_fix_pp8(void *pp8);

// Live apply (S5, mod.gfx.apply): fields < 0 (vsync < -1) = keep; vsync -1 = retail; w = h = 0 = the mode's default
// size.  Stored as pending + the device made lost (d3d9 only; returns 0 on d3d8 = needs a restart): retail's own
// lost-device path frees its RTs and calls Reset, where gfx_apply_pending() (d3d8_wrap's Reset, before
// gfx_fix_pp8) resolves the new geometry, restyles the window, rewrites 0x5cbc04/08 and reconfigures the
// widescreen remap; retail's reload then recreates its RTs at the new size.
typedef struct { int display, w, h, scale, vsync, refresh, set_aspect; float aspect; } GfxReq;
int   gfx_request(const GfxReq *q);
int   gfx_pending(void);
void  gfx_apply_pending(void);
int   gfx_parse_display(const char *s);   // GFX_* (GFX_RETAIL for unknown)
int   gfx_parse_vsync(const char *s);     // 1 / 0 / -1 retail
float gfx_parse_aspect(const char *s);    // 0 = 4:3, -1 = fill, else W/H
float gfx_want_aspect(void);
int   gfx_want_display(void);             // GFX_* as asked (GFX_RETAIL = retail's ini)
void  gfx_want_size(int *w, int *h);      // as asked (0 0 = the mode's default)

#ifdef __cplusplus
}
#endif

#endif
