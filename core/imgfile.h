// core/imgfile.h — the game's picture files as RGBA: uncompressed / RLE TGA (24 / 32 bit) and BMP (24 / 32 bit,
// BI_RGB).  Pure C (no Windows): the loader's asset layer and the host tools (tools/librecolor) share it.
//
// img_decode → top-down RGBA (BMP: alpha 255; the green key 0,255,0 stays a colour — D3DX keys it later).
// img_encode → a file of the same kind holding `rgba` (TGA → uncompressed 32-bit, bottom-up; BMP → the source's
// bit depth, bottom-up): what D3DX gets instead of the original bytes.
#ifndef RML_IMGFILE_H
#define RML_IMGFILE_H
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

enum { IMG_NONE = 0, IMG_TGA = 1, IMG_BMP24 = 2, IMG_BMP32 = 3 };

uint8_t *img_decode(const uint8_t *buf, size_t n, int *w, int *h, int *kind);   // malloc'd w*h*4, or NULL
uint8_t *img_encode(const uint8_t *rgba, int w, int h, int kind, size_t *n);    // malloc'd file bytes, or NULL

#ifdef __cplusplus
}
#endif
#endif
