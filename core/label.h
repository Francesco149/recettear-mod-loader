// core/label.h — painted text labels (heavy face, gradient, edge, shadow) as textures.  See label.c.
#ifndef RML_LABEL_H
#define RML_LABEL_H
#include <stdint.h>
typedef struct {
    char     face[64];      // GDI face name ("" = Arial Black)
    int      px;            // letter height in virtual pixels (8..96)
    int      weight;        // GDI weight (0 = heavy)
    int      italic;
    int      fat;           // 0..4: thicken the strokes by fat/3 pixel (stock faces are lighter than the game's painted labels)
    uint32_t top, bottom;   // fill gradient, 0xRRGGBB
    uint32_t edge_rgb;      // edge colour
    int      edge, shadow;  // edge width, shadow offset (pixels, 0..6)
} label_style;
// Build the label on the game's device (engine thread).  out = {texture, w, h, 0} — the shape of a retail texture
// slot, so the 2D quad call takes it.  Returns 0 on failure.
int label_make(void *dev8, const label_style *st, const char *text, int out[4]);
// Register the embedded Comic Relief faces (process-private) on first need; 1 = usable.
int label_relief_ready(void);
#endif
