// core/imgfile.c — TGA / BMP ⇄ RGBA.  See imgfile.h.
#include "imgfile.h"
#include <stdlib.h>
#include <string.h>

static unsigned rd16(const uint8_t *p) { return p[0] | p[1] << 8; }
static uint32_t rd32(const uint8_t *p) { return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24; }
static void wr16(uint8_t *p, unsigned v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); }
static void wr32(uint8_t *p, uint32_t v) { for (int i = 0; i < 4; i++) p[i] = (uint8_t)(v >> (8 * i)); }

static uint8_t *tga_decode(const uint8_t *b, size_t n, int *pw, int *ph) {
    if (n < 18 || b[1] != 0 || (b[2] != 2 && b[2] != 10)) return NULL;
    int w = (int)rd16(b + 12), h = (int)rd16(b + 14), bpp = b[16], desc = b[17];
    if (w <= 0 || h <= 0 || w > 8192 || h > 8192 || (bpp != 24 && bpp != 32)) return NULL;
    int bp = bpp / 8;
    size_t off = 18 + b[0], np = (size_t)w * h;
    uint8_t *px = malloc(np * 4);
    if (!px) return NULL;
    size_t i = 0;
    while (i < np) {
        size_t run = 1; int raw = 1;
        if (b[2] == 10) {
            if (off >= n) break;
            uint8_t c = b[off++];
            run = (c & 0x7f) + 1u; raw = !(c & 0x80);
        }
        for (size_t k = 0; k < run && i < np; k++, i++) {
            if (off + bp > n) { free(px); return NULL; }
            const uint8_t *s = b + off;
            uint8_t *d = px + i * 4;
            d[0] = s[2]; d[1] = s[1]; d[2] = s[0]; d[3] = bp == 4 ? s[3] : 255;
            if (b[2] == 2 || raw) off += bp;
        }
        if (b[2] == 10 && !raw) off += bp;
    }
    if (i < np) { free(px); return NULL; }
    // file rows: bottom-up unless desc bit 5; columns right-to-left if bit 4
    uint8_t *out = malloc(np * 4);
    if (!out) { free(px); return NULL; }
    for (int y = 0; y < h; y++) {
        int sy = (desc & 0x20) ? y : h - 1 - y;
        for (int x = 0; x < w; x++) {
            int sx = (desc & 0x10) ? w - 1 - x : x;
            memcpy(out + ((size_t)y * w + x) * 4, px + ((size_t)sy * w + sx) * 4, 4);
        }
    }
    free(px);
    *pw = w; *ph = h;
    return out;
}

static uint8_t *bmp_decode(const uint8_t *b, size_t n, int *pw, int *ph, int *kind) {
    if (n < 54 || b[0] != 'B' || b[1] != 'M') return NULL;
    uint32_t off = rd32(b + 10), hs = rd32(b + 14);
    if (hs < 40) return NULL;
    int32_t w = (int32_t)rd32(b + 18), h = (int32_t)rd32(b + 22);
    unsigned bpp = rd16(b + 28), comp = rd32(b + 30);
    if (comp != 0 || (bpp != 24 && bpp != 32) || w <= 0 || w > 8192 || h == 0 || h > 8192 || h < -8192) return NULL;
    int top = h < 0; if (top) h = -h;
    size_t stride = (((size_t)w * bpp / 8) + 3) & ~(size_t)3;
    if (off + stride * h > n) return NULL;
    uint8_t *out = malloc((size_t)w * h * 4);
    if (!out) return NULL;
    for (int y = 0; y < h; y++) {
        const uint8_t *row = b + off + stride * (size_t)(top ? y : h - 1 - y);
        for (int x = 0; x < w; x++) {
            const uint8_t *s = row + (size_t)x * (bpp / 8);
            uint8_t *d = out + ((size_t)y * w + x) * 4;
            d[0] = s[2]; d[1] = s[1]; d[2] = s[0]; d[3] = 255;
        }
    }
    *pw = w; *ph = h; *kind = bpp == 24 ? IMG_BMP24 : IMG_BMP32;
    return out;
}

uint8_t *img_decode(const uint8_t *buf, size_t n, int *w, int *h, int *kind) {
    *kind = IMG_NONE;
    if (!buf) return NULL;
    uint8_t *r = bmp_decode(buf, n, w, h, kind);
    if (r) return r;
    r = tga_decode(buf, n, w, h);
    if (r) *kind = IMG_TGA;
    return r;
}

uint8_t *img_encode(const uint8_t *rgba, int w, int h, int kind, size_t *n) {
    if (kind == IMG_TGA) {
        size_t sz = 18 + (size_t)w * h * 4;
        uint8_t *o = calloc(1, sz);
        if (!o) return NULL;
        o[2] = 2; wr16(o + 12, (unsigned)w); wr16(o + 14, (unsigned)h); o[16] = 32; o[17] = 8;
        for (int y = 0; y < h; y++)
            for (int x = 0; x < w; x++) {
                const uint8_t *s = rgba + ((size_t)(h - 1 - y) * w + x) * 4;
                uint8_t *d = o + 18 + ((size_t)y * w + x) * 4;
                d[0] = s[2]; d[1] = s[1]; d[2] = s[0]; d[3] = s[3];
            }
        *n = sz;
        return o;
    }
    if (kind == IMG_BMP24 || kind == IMG_BMP32) {
        unsigned bp = kind == IMG_BMP24 ? 3 : 4;
        size_t stride = ((size_t)w * bp + 3) & ~(size_t)3, sz = 54 + stride * h;
        uint8_t *o = calloc(1, sz);
        if (!o) return NULL;
        o[0] = 'B'; o[1] = 'M'; wr32(o + 2, (uint32_t)sz); wr32(o + 10, 54); wr32(o + 14, 40);
        wr32(o + 18, (uint32_t)w); wr32(o + 22, (uint32_t)h); wr16(o + 26, 1); wr16(o + 28, bp * 8);
        wr32(o + 34, (uint32_t)(stride * h)); wr32(o + 38, 2835); wr32(o + 42, 2835);
        for (int y = 0; y < h; y++)
            for (int x = 0; x < w; x++) {
                const uint8_t *s = rgba + ((size_t)(h - 1 - y) * w + x) * 4;
                uint8_t *d = o + 54 + stride * y + (size_t)x * bp;
                d[0] = s[2]; d[1] = s[1]; d[2] = s[0]; if (bp == 4) d[3] = 0;
            }
        *n = sz;
        return o;
    }
    return NULL;
}
