// core/widebg.h — wide pictures from side strips (S9): a mod registers, for a 4:3 full-screen picture (a game path),
// two strip pictures that continue it to the left and right (outpainted art).  In widescreen, when that picture is
// drawn covering the whole 4:3 view (any fullbg mode, while widebg_on()), wide.c keeps it centred and the D3D8 wrapper draws the
// strips beside it: same vertices (fade colour, winding) with x / u / v re-targeted, the strip texture bound, clamped
// addressing.  Margins wider than the strips stay black (pillarbox).
//
// Strip geometry: each strip file is the full height of the picture's rect (any scale: a 2× strip of a 480-row
// picture is 960 px tall); its width in picture texels = file width × rect h / file height.  The left strip's right
// edge touches the picture's left edge; the right strip's left edge its right edge.  On a narrower screen only the
// inner part of each strip shows.  inset k > 0: each strip's inner k texels (part of its width) cover the picture's
// outer k columns (a picture with a bright / dark border column: the strips own those columns).
// HD: a strip file `<name>` gets `<mod.assets.hd dir>widebg\<name>.png` instead when that exists (rml-hd --widen
// builds them from the strips + the user's picture, upscaled together); assets reloads and HD dir changes re-pick.
#ifndef RML_WIDEBG_H
#define RML_WIDEBG_H
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

struct lua_State;
typedef struct widebg widebg_t;

// a game picture (path as the asset layer normalises it) → its strips; files = any format retail's D3DX reads
// (PNG / TGA / BMP / DDS / JPG).  left / right NULL = drop the entry.  rect = the picture inside its texture, in texels
// of retail's logical texture (default 0 0 640 480).  0 = ok, else *err says why (static string).
int  widebg_set(const char *path, const char *left, const char *right, const int rect[4], int inset, const char **err);
const widebg_t *widebg_find(const char *path);   // NULL = none (path = assets_path's normalised form)
int  widebg_count(void);
int  widebg_on(void);                            // mod.screen.widen_on: the strips are drawn (default 1)
// draw-time (the engine's render thread; dev8 = the device retail uses, for D3DX): the strip texture (created on first
// use) and its geometry: *w = strip width in picture-rect texels, *u1 / *v1 = the image's extent in the texture
// (non-power-of-two images sit in a bigger texture).  NULL = not loadable (logged once).
void *widebg_tex(const widebg_t *e, int side, void *dev8, float *w, float *u1, float *v1);
void  widebg_rect(const widebg_t *e, int rect[4]);
int   widebg_inset(const widebg_t *e);            // texels each strip covers of the picture's edge
void  widebg_flush(void);                         // textures are re-created (HD pack changed) at their next draw
void  widebg_push_lua(struct lua_State *L);       // mod.screen.widen / widened (fields on the table at the top)

#ifdef __cplusplus
}
#endif
#endif
