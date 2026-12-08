// core/label.c — painted text labels (API 1.12): a string rendered once into a texture in the style of the game's
// own menu art (heavy face, vertical two-colour gradient, dark edge, drop shadow).  Retail's glyph text is one thin
// weight in one colour; its menu labels are painted art (bmp/pause.tga), so a mod's entry beside them needs this.
// Comic Sans MS missing (Wine / Proton) → the embedded Comic Relief.  GDI draws the coverage at 3× (grey antialias), we downsample, dilate for the edge and compose.  The texture is
// MANAGED (survives retail's device Reset) and is never freed (labels are few and cached by the caller).
#include "label.h"
#include "loader_internal.h"

#include <windows.h>
#include <d3d8.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>

#define SS 3

// Face fallback: Wine / Proton (the Steam Deck) ship no Comic Sans MS, and GDI then silently picks an unrelated face.
// The loader embeds Comic Relief (OFL 1.1, metric-compatible: same advance widths, so layouts made on Windows hold)
// and registers it process-private on first need.  Windows with Comic Sans keeps it.
extern const char rml_font_comicrelief[], rml_font_comicrelief_end[], rml_font_comicrelief_bold[], rml_font_comicrelief_bold_end[];
static int g_relief = 0;   // 0 = not tried, 1 = registered, -1 = failed

int label_relief_ready(void) {
    if (g_relief) return g_relief > 0;
    DWORD n1 = 0, n2 = 0;
    HANDLE a = AddFontMemResourceEx((void *)rml_font_comicrelief, (DWORD)(rml_font_comicrelief_end - rml_font_comicrelief), NULL, &n1);
    HANDLE b = AddFontMemResourceEx((void *)rml_font_comicrelief_bold, (DWORD)(rml_font_comicrelief_bold_end - rml_font_comicrelief_bold), NULL, &n2);
    g_relief = (a && b) ? 1 : -1;
    ml_log("[label] no Comic Sans MS on this system: embedded Comic Relief %s (%lu + %lu face(s))",
           g_relief > 0 ? "registered" : "FAILED to register", (unsigned long)n1, (unsigned long)n2);
    return g_relief > 0;
}

// Create the label font; a missing Comic Sans MS becomes Comic Relief.
static HFONT label_font(HDC dc, const label_style *st, int height) {
    const char *face = st->face[0] ? st->face : "Arial Black";
    int weight = st->weight > 0 ? st->weight : FW_HEAVY;
#define MKFONT(f) CreateFontA(height, 0, 0, 0, weight, st->italic, 0, 0, DEFAULT_CHARSET, OUT_TT_PRECIS, CLIP_DEFAULT_PRECIS, \
                              ANTIALIASED_QUALITY, DEFAULT_PITCH | FF_DONTCARE, f)
    HFONT font = MKFONT(face);
    if (font && _stricmp(face, "Comic Sans MS") == 0) {
        char got[LF_FACESIZE] = "";
        HGDIOBJ o = SelectObject(dc, font);
        GetTextFaceA(dc, sizeof got, got);
        SelectObject(dc, o);
        if (_stricmp(got, face) != 0 && label_relief_ready()) {
            HFONT alt = MKFONT("Comic Relief");
            if (alt) { DeleteObject(font); font = alt; }
        }
    }
#undef MKFONT
    return font;
}
static float cov_at(const float *c, int w, int h, int x, int y) { return (x < 0 || y < 0 || x >= w || y >= h) ? 0.f : c[y * w + x]; }

int label_make(void *dev8, const label_style *st, const char *text, int out[4]) {
    IDirect3DDevice8 *dev = (IDirect3DDevice8 *)dev8;
    if (!dev || !text || !*text) return 0;
    int px = st->px < 8 ? 8 : st->px > 96 ? 96 : st->px;
    int edge = st->edge < 0 ? 0 : st->edge > 6 ? 6 : st->edge;
    int sh = st->shadow < 0 ? 0 : st->shadow > 6 ? 6 : st->shadow;
    HDC dc = CreateCompatibleDC(NULL);
    if (!dc) return 0;
    HFONT font = label_font(dc, st, -px * SS);
    HGDIOBJ old_font = SelectObject(dc, font);
    SIZE sz = { 0, 0 };
    GetTextExtentPoint32A(dc, text, (int)strlen(text), &sz);
    int pad = edge + sh + 2 + (st->fat > 0 ? st->fat : 0);
    int w = (sz.cx + SS - 1) / SS + 2 * pad + px / 4, h = (sz.cy + SS - 1) / SS + 2 * pad;   // + px/4: italic / overhang room
    if (w > 1024) w = 1024;
    int bw = w * SS, bh = h * SS, ok = 0;
    BITMAPINFO bi; memset(&bi, 0, sizeof bi);
    bi.bmiHeader.biSize = sizeof bi.bmiHeader; bi.bmiHeader.biWidth = bw; bi.bmiHeader.biHeight = -bh;
    bi.bmiHeader.biPlanes = 1; bi.bmiHeader.biBitCount = 32; bi.bmiHeader.biCompression = BI_RGB;
    uint32_t *bits = NULL;
    HBITMAP bmp = CreateDIBSection(dc, &bi, DIB_RGB_COLORS, (void **)&bits, NULL, 0);
    float *cov = (float *)calloc((size_t)w * h, sizeof(float)), *edg = (float *)calloc((size_t)w * h, sizeof(float));
    IDirect3DTexture8 *tex = NULL;
    if (bmp && bits && cov && edg) {
        HGDIOBJ old_bmp = SelectObject(dc, bmp);
        memset(bits, 0, (size_t)bw * bh * 4);
        SetBkMode(dc, TRANSPARENT); SetTextColor(dc, RGB(255, 255, 255));
        TextOutA(dc, pad * SS, pad * SS, text, (int)strlen(text));
        GdiFlush();
        int fat = st->fat < 0 ? 0 : st->fat > 4 ? 4 : st->fat;             // fatten in the 3× bitmap (a disc max): stays crisp
        if (fat) {
            uint8_t *g0 = (uint8_t *)malloc((size_t)bw * bh);
            if (g0) {
                for (int i = 0; i < bw * bh; i++) g0[i] = (uint8_t)((bits[i] >> 8) & 0xff);
                for (int y = 0; y < bh; y++) for (int x = 0; x < bw; x++) {
                    unsigned m = g0[y * bw + x];
                    for (int j = -fat; j <= fat && m < 255; j++) for (int i = -fat; i <= fat; i++) {
                        if (i * i + j * j > fat * fat || x + i < 0 || y + j < 0 || x + i >= bw || y + j >= bh) continue;
                        unsigned v = g0[(y + j) * bw + x + i];
                        if (v > m) m = v;
                    }
                    bits[y * bw + x] = m << 8;
                }
                free(g0);
            }
        }
        for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) {          // box downsample of the green channel
            unsigned s = 0;
            for (int j = 0; j < SS; j++) for (int i = 0; i < SS; i++) s += (bits[(y * SS + j) * bw + x * SS + i] >> 8) & 0xff;
            cov[y * w + x] = (float)s / (255.f * SS * SS);
        }
        for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) {          // the edge: coverage dilated by a soft disc
            float m = 0;
            for (int j = -edge - 1; j <= edge + 1; j++) for (int i = -edge - 1; i <= edge + 1; i++) {
                float d = (float)sqrt((double)(i * i + j * j)), k = d <= edge ? 1.f : d >= edge + 1 ? 0.f : edge + 1 - d;   // 1 inside the width, a one-pixel ramp outside
                float v = k * cov_at(cov, w, h, x + i, y + j);
                if (v > m) m = v;
            }
            edg[y * w + x] = m;
        }
        int y0 = h, y1 = 0;                                                // the gradient spans the inked rows
        for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) if (cov[y * w + x] > 0.5f) { if (y < y0) y0 = y; if (y > y1) y1 = y; }
        if (y1 <= y0) { y0 = 0; y1 = h - 1; }
        D3DLOCKED_RECT lr;
        if (SUCCEEDED(IDirect3DDevice8_CreateTexture(dev, (UINT)w, (UINT)h, 1, 0, D3DFMT_A8R8G8B8, D3DPOOL_MANAGED, &tex)) && tex
            && SUCCEEDED(IDirect3DTexture8_LockRect(tex, 0, &lr, NULL, 0))) {
            for (int y = 0; y < h; y++) {
                uint32_t *row = (uint32_t *)((uint8_t *)lr.pBits + (size_t)y * lr.Pitch);
                float t = (float)(y - y0) / (float)(y1 - y0); t = t < 0 ? 0 : t > 1 ? 1 : t;
                float fr = (float)((st->top >> 16) & 255) * (1 - t) + (float)((st->bottom >> 16) & 255) * t;
                float fg = (float)((st->top >> 8) & 255) * (1 - t) + (float)((st->bottom >> 8) & 255) * t;
                float fb = (float)(st->top & 255) * (1 - t) + (float)(st->bottom & 255) * t;
                float er = (float)((st->edge_rgb >> 16) & 255), eg = (float)((st->edge_rgb >> 8) & 255), eb = (float)(st->edge_rgb & 255);
                for (int x = 0; x < w; x++) {
                    float c = cov[y * w + x], e = edg[y * w + x], s = sh ? 0.55f * cov_at(edg, w, h, x - sh, y - sh) : 0.f;
                    // shadow (black) under edge under fill, straight alpha
                    float a = s, r = 0, g = 0, b = 0;
                    r = r * (1 - e) + er * e; g = g * (1 - e) + eg * e; b = b * (1 - e) + eb * e; a = a + e * (1 - a);
                    r = r * (1 - c) + fr * c; g = g * (1 - c) + fg * c; b = b * (1 - c) + fb * c; a = a + c * (1 - a);
                    row[x] = ((uint32_t)(a * 255.f + .5f) << 24) | ((uint32_t)(r + .5f) << 16) | ((uint32_t)(g + .5f) << 8) | (uint32_t)(b + .5f);
                }
            }
            IDirect3DTexture8_UnlockRect(tex, 0);
            out[0] = (int)(uintptr_t)tex; out[1] = w; out[2] = h; out[3] = 0;
            ok = 1;
        } else if (tex) { IDirect3DTexture8_Release(tex); }
        SelectObject(dc, old_bmp);
    }
    free(cov); free(edg);
    if (bmp) DeleteObject(bmp);
    SelectObject(dc, old_font); DeleteObject(font); DeleteDC(dc);
    if (!ok) ml_log("[label] could not build \"%s\"", text);
    return ok;
}
