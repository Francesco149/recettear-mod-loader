// core/recolor.h — region recolour: segment a picture into named regions from shipped *rules* (colour seeds in
// CIELAB + per-image rectangles — never pixels, DESIGN invariant 9), then recolour regions in LAB keeping the
// shading.  Pure C (no Windows): the loader's asset layer runs it on load (any thread) and the authoring tool
// (`../recettear-mods/tools/wardrobe/`) runs the same code through tools/librecolor (ctypes).
//
// Rules text (one directive per line, '#' comments, coordinates in top-down pixels, x1 / y1 exclusive):
//   region ID Display name…        a region (ID "keep*" = hidden: pixels it wins are never recoloured)
//   seed ID L a b tol              a colour seed (LAB, tolerance in weighted ΔE; lightness counts lw × ΔL)
//   lw ID w                        the region's lightness weight (default 0.5: shading varies L most)
//   image GLOB                     an image block (lower case, '/', * ? globs; the first matching block wins)
//     seed ID L a b tol            more seeds for this image (added to the region's global ones)
//     drop ID                      the region's global seeds don't apply to this image
//     only ID x0 y0 x1 y1          the region only inside these rects (their union)
//     not ID x0 y0 x1 y1           the region never inside
//     none x0 y0 x1 y1             no region inside (another character in the picture)
// A pixel joins the region whose nearest seed is closest (distance / tol < 1); weight 1 up to 0.6, then fading to
// 0 at 1 (soft edges).  Alpha 0 and the BMP key colour (0, 255, 0) never join.
#ifndef RML_RECOLOR_H
#define RML_RECOLOR_H
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define RR_MAX_REGIONS 24
#define RR_NONE 255

typedef struct rr_rules rr_rules;

typedef struct { int on; float L, a, b; } rr_target;   // per region; on = 0 → the region stays original

rr_rules   *rr_parse(const char *text, char *err, int errlen);
void        rr_free(rr_rules *r);
int         rr_regions(const rr_rules *r);                 // count (hidden ones included)
const char *rr_region_id(const rr_rules *r, int i);
const char *rr_region_name(const rr_rules *r, int i);
int         rr_region_hidden(const rr_rules *r, int i);
int         rr_images(const rr_rules *r);                  // image blocks
const char *rr_image_glob(const rr_rules *r, int i);
int         rr_match(const rr_rules *r, const char *path); // image block for a path (lower case, '/'), or -1

// seg[i] = region (RR_NONE = none), wt[i] = 0..255; rgba top-down.  Returns pixels assigned.
int  rr_segment(const rr_rules *r, int image, const uint8_t *rgba, int w, int h, uint8_t *seg, uint8_t *wt);
// recolour in place: regions with t[i].on move to t[i]; returns pixels changed (0 = untouched bytes)
int  rr_apply(const rr_rules *r, const uint8_t *seg, const uint8_t *wt, uint8_t *rgba, int w, int h,
              const rr_target *t);
void rr_rgb_to_lab(int R, int G, int B, float *L, float *a, float *b);
void rr_lab_to_rgb(float L, float a, float b, int *R, int *G, int *B);

#ifdef __cplusplus
}
#endif
#endif
