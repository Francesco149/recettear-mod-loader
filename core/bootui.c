// core/bootui.c — the loading screen and the first-time mod setup screens, drawn in the game's own window.
// See bootui.h for the model.  Look: the launcher's Game Mode screen (launcher/gui/src/gamemode.rs): dark warm
// background, gold accents, big rows, a gold frame on the focused row; laid out for 1280×800 and scaled.
#define CINTERFACE
#define COBJMACROS
#include <windows.h>
#include <d3d8.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>
#include <stdint.h>

#include "bootui.h"
#include "loader_internal.h"
#include "config.h"
#include "edition.h"
#include "label.h"

#define DAT_HWND 0x73dfc7cu

#define C_BG    RGB(26, 18, 12)
#define C_ROW   RGB(44, 36, 28)
#define C_ROWA  RGB(74, 50, 22)
#define C_WARNB RGB(58, 32, 18)
#define C_GOLD  RGB(243, 210, 122)
#define C_TEXT  RGB(235, 228, 214)
#define C_DIM   RGB(160, 150, 135)
#define C_WARN  RGB(230, 160, 70)
#define C_TRACK RGB(60, 48, 36)

enum { SCR_NONE, SCR_LOAD, SCR_ASK, SCR_PROG, SCR_NOTE };
enum { PH_OFF, PH_GDI, PH_DEV };

typedef struct { RECT r; int id; } Btn;

static struct {
    DWORD   t0;                     // DLL attach
    HWND    hwnd;
    WNDPROC orig;
    int     splash;                 // the loading screen is wanted (until the first scene)
    int     phase, screen;
    // canvas
    HDC     mdc;
    HBITMAP dib;
    HGDIOBJ old;
    void   *bits;
    int     w, h;
    double  s;                      // layout scale (1 = 1280×800)
    struct { int px, bold; HFONT f; } font[16];
    int     nfont;
    const char *face;
    // loading
    char    status[200];
    int     anim;
    DWORD   last_pulse;
    // modal screens
    BootAsk ask;
    char    note_title[200], note_body[1200];
    char    prog_title[200], prog_text[260];
    double  prog_frac;
    DWORD   prog_last;
    Btn     btn[4];
    int     nbtn, focus, down, result, modal, repost_close;
    DWORD   modal_t0;
    int     cursor_ups;
    // device
    IDirect3DDevice8  *dev;
    IDirect3DSurface8 *img;
    DWORD   tid;
    int     dev_fail;
} B;

// ── clock / log ──────────────────────────────────────────────────────────────────────────────────────────
void bootui_attach(void) { B.t0 = GetTickCount(); }
void bootui_mark(const char *fmt, ...) {
    char b[300];
    va_list ap; va_start(ap, fmt); _vsnprintf(b, sizeof b, fmt, ap); va_end(ap);
    b[sizeof b - 1] = 0;
    ml_log("[boot] +%lu ms: %s", (unsigned long)(GetTickCount() - B.t0), b);
}
int bootui_active(void) { return B.phase != PH_OFF; }

// ── canvas ───────────────────────────────────────────────────────────────────────────────────────────────
static void fonts_drop(void) {
    for (int i = 0; i < B.nfont; i++) DeleteObject(B.font[i].f);
    B.nfont = 0;
}
static void canvas_free(void) {
    fonts_drop();
    if (B.mdc) { SelectObject(B.mdc, B.old); DeleteDC(B.mdc); B.mdc = NULL; }
    if (B.dib) { DeleteObject(B.dib); B.dib = NULL; }
    B.bits = NULL; B.w = B.h = 0;
}
static int canvas(int w, int h) {
    if (w <= 0 || h <= 0) return 0;
    if (B.mdc && B.w == w && B.h == h) return 1;
    canvas_free();
    BITMAPINFO bi; memset(&bi, 0, sizeof bi);
    bi.bmiHeader.biSize = sizeof bi.bmiHeader;
    bi.bmiHeader.biWidth = w; bi.bmiHeader.biHeight = -h;   // top-down: row 0 first, as a D3D surface
    bi.bmiHeader.biPlanes = 1; bi.bmiHeader.biBitCount = 32; bi.bmiHeader.biCompression = BI_RGB;
    HDC sdc = GetDC(NULL);
    B.mdc = CreateCompatibleDC(sdc);
    B.dib = CreateDIBSection(sdc, &bi, DIB_RGB_COLORS, &B.bits, NULL, 0);
    ReleaseDC(NULL, sdc);
    if (!B.mdc || !B.dib || !B.bits) { canvas_free(); return 0; }
    B.old = SelectObject(B.mdc, B.dib);
    B.w = w; B.h = h;
    double sx = w / 1280.0, sy = h / 800.0;
    B.s = sx < sy ? sx : sy;
    if (B.s < 0.4) B.s = 0.4;
    SetBkMode(B.mdc, TRANSPARENT);
    return 1;
}
static int S(double v) { return (int)(v * B.s + 0.5); }

// The face: a clean UI face the system has, else the embedded Comic Relief (Wine / Proton may have none of them).
static int face_exists(const char *face) {
    HFONT f = CreateFontA(-20, 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, OUT_TT_PRECIS, CLIP_DEFAULT_PRECIS,
                          ANTIALIASED_QUALITY, DEFAULT_PITCH | FF_DONTCARE, face);
    if (!f) return 0;
    char got[LF_FACESIZE] = "";
    HGDIOBJ o = SelectObject(B.mdc, f);
    GetTextFaceA(B.mdc, sizeof got, got);
    SelectObject(B.mdc, o);
    DeleteObject(f);
    return _stricmp(got, face) == 0;
}
static HFONT font(double px, int bold) {
    int p = S(px);
    if (p < 9) p = 9;
    for (int i = 0; i < B.nfont; i++) if (B.font[i].px == p && B.font[i].bold == bold) return B.font[i].f;
    if (!B.face) {
        static const char *try[] = { "Segoe UI", "Tahoma", "Verdana", "Arial" };
        for (unsigned i = 0; i < sizeof try / sizeof *try && !B.face; i++) if (face_exists(try[i])) B.face = try[i];
        if (!B.face) B.face = label_relief_ready() ? "Comic Relief" : "Arial";
        ml_log("[boot] screen face: %s", B.face);
    }
    HFONT f = CreateFontA(-p, 0, 0, 0, bold ? FW_BOLD : FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, OUT_TT_PRECIS, CLIP_DEFAULT_PRECIS,
                          ANTIALIASED_QUALITY, DEFAULT_PITCH | FF_DONTCARE, B.face);
    if (B.nfont < 16) { B.font[B.nfont].px = p; B.font[B.nfont].bold = bold; B.font[B.nfont].f = f; B.nfont++; }
    return f;
}

static WCHAR *widen(const char *s) {                       // UTF-8 → UTF-16 (caller frees)
    int n = MultiByteToWideChar(CP_UTF8, 0, s ? s : "", -1, NULL, 0);
    WCHAR *w = (WCHAR *)malloc(sizeof(WCHAR) * (size_t)(n > 0 ? n : 1));
    if (!w) return NULL;
    if (n > 0) MultiByteToWideChar(CP_UTF8, 0, s ? s : "", -1, w, n); else w[0] = 0;
    return w;
}
// Draw (or, draw = 0, only measure) text in the box [x, x+w) from y down; returns its height.
static int text(int draw, int x, int y, int w, const char *s, double px, int bold, COLORREF c, UINT flags) {
    WCHAR *ws = widen(s);
    if (!ws) return 0;
    HGDIOBJ o = SelectObject(B.mdc, font(px, bold));
    RECT r = { x, y, x + w, y + 4000 };
    RECT m = r;
    DrawTextW(B.mdc, ws, -1, &m, flags | DT_NOPREFIX | DT_CALCRECT);
    int hgt = m.bottom - m.top;
    if (draw) {
        SetTextColor(B.mdc, c);
        r.bottom = y + hgt;
        DrawTextW(B.mdc, ws, -1, &r, flags | DT_NOPREFIX);
    }
    SelectObject(B.mdc, o);
    free(ws);
    return hgt;
}
static void fill(const RECT *r, COLORREF c) {
    HBRUSH b = CreateSolidBrush(c);
    FillRect(B.mdc, r, b);
    DeleteObject(b);
}
static void round_rect(const RECT *r, int rad, COLORREF fillc, COLORREF edge, int edge_w) {
    HBRUSH b = CreateSolidBrush(fillc);
    HPEN p = edge_w > 0 ? CreatePen(PS_INSIDEFRAME, edge_w, edge) : CreatePen(PS_SOLID, 1, fillc);
    HGDIOBJ ob = SelectObject(B.mdc, b), op = SelectObject(B.mdc, p);
    RoundRect(B.mdc, r->left, r->top, r->right, r->bottom, rad * 2, rad * 2);
    SelectObject(B.mdc, ob); SelectObject(B.mdc, op);
    DeleteObject(b); DeleteObject(p);
}

// ── screens ──────────────────────────────────────────────────────────────────────────────────────────────
static void draw_footer(void) {
    int m = S(28), fh = S(22);
    char v[120];
    _snprintf(v, sizeof v, "%s %s", RML_ML_NAME, RML_ML_VERSION); v[sizeof v - 1] = 0;
    text(1, m, B.h - m - fh, B.w / 2 - m, v, 16, 0, C_DIM, DT_LEFT | DT_SINGLELINE);
}
static void draw_load(void) {
    int cy = B.h * 42 / 100;
    text(1, 0, cy - S(60), B.w, RML_ML_NAME, 46, 1, C_GOLD, DT_CENTER | DT_SINGLELINE);
    text(1, S(40), cy + S(8), B.w - S(80), B.status[0] ? B.status : "Starting\xe2\x80\xa6", 22, 0, C_TEXT,
         DT_CENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
    int n = 5, d = S(12), gap = S(26), x0 = (B.w - ((n - 1) * gap + d)) / 2, y = cy + S(62);
    for (int i = 0; i < n; i++) {
        RECT r = { x0 + i * gap, y, x0 + i * gap + d, y + d };
        round_rect(&r, d / 2, i == B.anim % n ? C_GOLD : C_ROWA, 0, 0);
    }
    draw_footer();
    text(1, B.w / 2, B.h - S(28) - S(22), B.w / 2 - S(28), "Hold L1 or Shift while the game starts to play without mods",
         16, 0, C_DIM, DT_RIGHT | DT_SINGLELINE | DT_END_ELLIPSIS);
}

// one big row button; returns its height
static int row_btn(int draw, int idx, int id, int x, int y, int w, const char *label, const char *sub, int accent) {
    int h = S(64);
    if (draw) {
        RECT r = { x, y, x + w, y + h };
        if (idx < 4) { B.btn[idx].r = r; B.btn[idx].id = id; if (B.nbtn < idx + 1) B.nbtn = idx + 1; }
        int foc = B.focus == idx;
        if (foc) {
            RECT o = { r.left - S(4), r.top - S(4), r.right + S(4), r.bottom + S(4) };
            round_rect(&o, S(13), C_GOLD, 0, 0);
        }
        round_rect(&r, S(10), accent ? C_ROWA : C_ROW, 0, 0);
        HGDIOBJ o = SelectObject(B.mdc, font(26, 0));
        WCHAR *wl = widen(label);
        SIZE sz = { 0, 0 };
        if (wl) GetTextExtentPoint32W(B.mdc, wl, lstrlenW(wl), &sz);
        SelectObject(B.mdc, o);
        free(wl);
        text(1, x + S(22), y + (h - S(34)) / 2, w - S(44), label, 26, 0, accent ? C_GOLD : C_TEXT, DT_LEFT | DT_SINGLELINE);
        if (sub) text(1, x + S(22) + sz.cx + S(18), y + (h - S(24)) / 2, w - S(62) - sz.cx, sub, 18, 0, C_DIM,
                      DT_LEFT | DT_SINGLELINE | DT_END_ELLIPSIS);
    }
    return h;
}
// a card: optional heading + wrapped body
static int card(int draw, int x, int y, int w, const char *head, COLORREF headc, int head_bold, const char *body, double px,
                COLORREF bg) {
    int pad = S(18);
    int hh = head ? text(0, x + pad, y, w - 2 * pad, head, 17, head_bold, 0, DT_LEFT | DT_SINGLELINE) + S(6) : 0;
    int bh = text(0, x + pad, y, w - 2 * pad, body, px, 0, 0, DT_LEFT | DT_WORDBREAK);
    int h = pad + hh + bh + pad;
    if (draw) {
        RECT r = { x, y, x + w, y + h };
        round_rect(&r, S(10), bg, 0, 0);
        if (head) text(1, x + pad, y + pad, w - 2 * pad, head, 17, head_bold, headc, DT_LEFT | DT_SINGLELINE);
        text(1, x + pad, y + pad + hh, w - 2 * pad, body, px, 0, C_TEXT, DT_LEFT | DT_WORDBREAK);
    }
    return h;
}
static const char *HINT = "D-pad / arrow keys: move      A / Enter: choose      B / Esc: not now      Mouse or touch: click";

// The consent screen.  f scales the body text (shrunk until the column fits the window).
static int ask_layout(int draw, int y0, double f) {
    const BootAsk *q = &B.ask;
    int W = S(1000);
    if (W > B.w - S(80)) W = B.w - S(80);
    int x = (B.w - W) / 2, y = y0;
    char line[700];
    y += text(draw, x, y, W, "FIRST-TIME MOD SETUP", 17, 1, C_GOLD, DT_LEFT | DT_SINGLELINE) + S(6);
    _snprintf(line, sizeof line, "\xe2\x80\x9c%s\xe2\x80\x9d needs a one-time setup before it can be used", q->title);
    line[sizeof line - 1] = 0;
    y += text(draw, x, y, W, line, 32 * (f < 0.8 ? 0.8 : f), 1, C_TEXT, DT_LEFT | DT_WORDBREAK) + S(6);
    _snprintf(line, sizeof line, "%s%s%s%s%s      %s", q->id, q->version[0] ? " " : "", q->version, q->authors[0] ? "  by " : "",
              q->authors, q->folder);
    line[sizeof line - 1] = 0;
    y += text(draw, x, y, W, line, 16, 0, C_DIM, DT_LEFT | DT_SINGLELINE | DT_PATH_ELLIPSIS) + S(16);
    y += card(draw, x, y, W, "What the mod says its setup does", C_DIM, 0, q->summary, 20 * f, C_ROW) + S(12);
    y += card(draw, x, y, W, "Security warning", C_WARN, 1,
              "Mods are programs. This setup, and the mod itself, run with the same access to your files and your computer "
              "as the game. The mod loader cannot check what a mod really does. Continue only if you trust this mod and the "
              "place you got it from.", 18 * f, C_WARNB) + S(20);
    y += row_btn(draw, 0, 1, x, y, W, "Run the setup", "then start the game with this mod", 1) + S(12);
    y += row_btn(draw, 1, 0, x, y, W, "Not now", "start the game without this mod; you are asked again next time", 0) + S(16);
    y += text(draw, x, y, W, HINT, 15, 0, C_DIM, DT_CENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
    return y - y0;
}
static void draw_ask(void) {
    double f = 1.0;
    int hgt = ask_layout(0, 0, f);
    for (int i = 0; i < 8 && hgt > B.h - S(48); i++) { f *= 0.9; hgt = ask_layout(0, 0, f); }
    int y0 = (B.h - hgt) / 2;
    if (y0 < S(16)) y0 = S(16);
    B.nbtn = 0;
    ask_layout(1, y0, f);
}
static int note_layout(int draw, int y0) {
    int W = S(900);
    if (W > B.w - S(80)) W = B.w - S(80);
    int x = (B.w - W) / 2, y = y0;
    y += text(draw, x, y, W, "MOD SETUP FAILED", 17, 1, C_WARN, DT_LEFT | DT_SINGLELINE) + S(6);
    y += text(draw, x, y, W, B.note_title, 30, 1, C_TEXT, DT_LEFT | DT_WORDBREAK) + S(16);
    y += card(draw, x, y, W, NULL, 0, 0, B.note_body, 19, C_ROW) + S(20);
    y += row_btn(draw, 0, 0, x, y, W, "OK", "start the game", 1) + S(16);
    y += text(draw, x, y, W, "A / Enter / click: continue", 15, 0, C_DIM, DT_CENTER | DT_SINGLELINE);
    return y - y0;
}
static void draw_note(void) {
    int hgt = note_layout(0, 0), y0 = (B.h - hgt) / 2;
    if (y0 < S(16)) y0 = S(16);
    B.nbtn = 0;
    note_layout(1, y0);
}
static void draw_prog(void) {
    int W = S(900);
    if (W > B.w - S(80)) W = B.w - S(80);
    int x = (B.w - W) / 2, y = B.h * 34 / 100;
    y += text(1, x, y, W, "FIRST-TIME MOD SETUP", 17, 1, C_GOLD, DT_LEFT | DT_SINGLELINE) + S(6);
    y += text(1, x, y, W, B.prog_title, 30, 1, C_TEXT, DT_LEFT | DT_WORDBREAK) + S(4);
    y += text(1, x, y, W, "One time only. The game starts when this is done.", 18, 0, C_DIM, DT_LEFT | DT_SINGLELINE) + S(20);
    RECT bar = { x, y, x + W, y + S(26) };
    round_rect(&bar, S(13), C_TRACK, 0, 0);
    double fr = B.prog_frac < 0 ? 0 : B.prog_frac > 1 ? 1 : B.prog_frac;
    int fw = (int)((W - S(6)) * fr);
    if (fw >= S(20)) {
        RECT fl = { x + S(3), y + S(3), x + S(3) + fw, y + S(23) };
        round_rect(&fl, S(10), C_GOLD, 0, 0);
    }
    y += S(26) + S(14);
    char pct[16];
    _snprintf(pct, sizeof pct, "%d%%", (int)(fr * 100 + 0.5));
    text(1, x, y, W, pct, 18, 0, C_TEXT, DT_RIGHT | DT_SINGLELINE);
    text(1, x, y, W - S(70), B.prog_text, 18, 0, C_DIM, DT_LEFT | DT_SINGLELINE | DT_PATH_ELLIPSIS);
    draw_footer();
}
static void render(void) {
    if (!B.mdc) return;
    RECT all = { 0, 0, B.w, B.h };
    fill(&all, C_BG);
    switch (B.screen) {
    case SCR_ASK:  draw_ask(); break;
    case SCR_NOTE: draw_note(); break;
    case SCR_PROG: draw_prog(); break;
    default:       draw_load(); break;
    }
    GdiFlush();
}

// ── output ───────────────────────────────────────────────────────────────────────────────────────────────
static void blit(void) {
    if (!B.hwnd || !B.mdc) return;
    HDC dc = GetDC(B.hwnd);
    if (!dc) return;
    BitBlt(dc, 0, 0, B.w, B.h, B.mdc, 0, 0, SRCCOPY);
    ReleaseDC(B.hwnd, dc);
}
static void dev_drop(void) {
    if (B.img) { IDirect3DSurface8_Release(B.img); B.img = NULL; }
    B.dev = NULL;
}
static int dev_present(void) {
    if (!B.dev || !B.img || !B.bits) return 0;
    D3DLOCKED_RECT lr;
    if (FAILED(IDirect3DSurface8_LockRect(B.img, &lr, NULL, 0))) return 0;
    const uint8_t *src = (const uint8_t *)B.bits;
    uint8_t *dst = (uint8_t *)lr.pBits;
    for (int y = 0; y < B.h; y++) memcpy(dst + (size_t)y * (size_t)lr.Pitch, src + (size_t)y * (size_t)B.w * 4, (size_t)B.w * 4);
    IDirect3DSurface8_UnlockRect(B.img);
    IDirect3DSurface8 *bb = NULL;
    if (FAILED(IDirect3DDevice8_GetBackBuffer(B.dev, 0, D3DBACKBUFFER_TYPE_MONO, &bb)) || !bb) return 0;
    HRESULT hr = IDirect3DDevice8_CopyRects(B.dev, B.img, NULL, 0, bb, NULL);
    IDirect3DSurface8_Release(bb);
    if (FAILED(hr)) return 0;
    return SUCCEEDED(IDirect3DDevice8_Present(B.dev, NULL, NULL, NULL, NULL));
}
// Repaint whatever phase we are in (main thread).
static void show(void) {
    if (B.phase == PH_GDI) {
        RECT c;
        if (!B.hwnd || !GetClientRect(B.hwnd, &c) || !canvas(c.right - c.left, c.bottom - c.top)) return;
        render();
        blit();
    } else if (B.phase == PH_DEV && GetCurrentThreadId() == B.tid && !B.dev_fail) {
        render();
        if (!dev_present()) {
            B.dev_fail = 1;
            ml_log("[boot] the loading screen cannot be shown through the device (left as it is until the first frame)");
        }
    }
}

// ── the window ───────────────────────────────────────────────────────────────────────────────────────────
static int hit(int x, int y) {
    POINT p = { x, y };
    for (int i = 0; i < B.nbtn; i++) if (PtInRect(&B.btn[i].r, p)) return i;
    return -1;
}
static void move_focus(int d) {
    if (B.nbtn <= 0) return;
    int f = B.focus + d;
    if (f < 0) f = 0;
    if (f >= B.nbtn) f = B.nbtn - 1;
    if (f != B.focus) { B.focus = f; show(); }
}
static void choose(int idx) { if (idx >= 0 && idx < B.nbtn) B.result = B.btn[idx].id; }
static void cancel(void) { B.result = 0; }

static LRESULT CALLBACK boot_proc(HWND h, UINT m, WPARAM w, LPARAM l) {
    if (B.phase == PH_OFF && !B.modal) return CallWindowProcA(B.orig, h, m, w, l);
    switch (m) {
    case WM_ERASEBKGND: return 1;
    case WM_PAINT:
        if (B.phase == PH_GDI) {
            PAINTSTRUCT ps;
            HDC dc = BeginPaint(h, &ps);
            if (B.mdc) BitBlt(dc, 0, 0, B.w, B.h, B.mdc, 0, 0, SRCCOPY);
            EndPaint(h, &ps);
        } else ValidateRect(h, NULL);
        return 0;
    case WM_SIZE:
        if (B.phase == PH_GDI) show();
        break;
    }
    if (B.modal) {
        switch (m) {
        case WM_SETCURSOR:
            if (LOWORD(l) == HTCLIENT) { SetCursor(LoadCursorA(NULL, (LPCSTR)IDC_ARROW)); return TRUE; }
            break;
        case WM_MOUSEMOVE: {
            int i = hit((short)LOWORD(l), (short)HIWORD(l));
            if (i >= 0 && i != B.focus) { B.focus = i; show(); }
            return 0;
        }
        case WM_LBUTTONDOWN: B.down = hit((short)LOWORD(l), (short)HIWORD(l)); if (B.down >= 0 && B.down != B.focus) { B.focus = B.down; show(); } return 0;
        case WM_LBUTTONUP: {
            int i = hit((short)LOWORD(l), (short)HIWORD(l));
            if (i >= 0 && i == B.down) choose(i);
            B.down = -1;
            return 0;
        }
        case WM_KEYDOWN: {
            int held = (l & (1 << 30)) != 0;                       // down before this screen opened / auto-repeat
            switch (w) {
            case VK_UP: case VK_LEFT:               move_focus(-1); break;
            case VK_DOWN: case VK_RIGHT: case VK_TAB: move_focus(+1); break;
            case VK_RETURN: case VK_SPACE:          if (!held) choose(B.focus); break;
            case VK_ESCAPE: case VK_BACK:           if (!held) cancel(); break;
            case 'Y':                               if (!held && B.screen == SCR_ASK) B.result = 1; break;
            case 'N':                               if (!held) cancel(); break;
            }
            return 0;
        }
        case WM_KEYUP: case WM_CHAR: case WM_RBUTTONDOWN: case WM_RBUTTONUP: case WM_MBUTTONDOWN: case WM_MBUTTONUP:
        case WM_LBUTTONDBLCLK: case WM_MOUSEWHEEL:
            return 0;
        case WM_CLOSE:
            B.repost_close = 1; cancel();
            return 0;
        }
    }
    return CallWindowProcA(B.orig, h, m, w, l);
}

static BOOL CALLBACK find_game_wnd(HWND h, LPARAM lp) {
    if (!IsWindowVisible(h) || GetWindow(h, GW_OWNER)) return TRUE;
    *(HWND *)lp = h;
    return FALSE;
}
static int hook_window(void) {
    if (B.hwnd) return 1;
    HWND h = edition_known() ? (HWND)(uintptr_t)*(volatile uint32_t *)DAT_HWND : NULL;
    if (!h || !IsWindow(h)) { h = NULL; EnumThreadWindows(GetCurrentThreadId(), find_game_wnd, (LPARAM)&h); }
    if (!h) { ml_log("[boot] no game window: no loader screens"); return 0; }
    B.hwnd = h;
    B.down = -1;
    B.orig = (WNDPROC)(LONG_PTR)SetWindowLongA(h, GWL_WNDPROC, (LONG)(LONG_PTR)boot_proc);
    // A window that doesn't answer for 5 s is replaced by Windows' washed-out "not responding" copy: the game's main
    // thread is busy loading for longer than that on a slow disk.
    HMODULE u = GetModuleHandleA("user32.dll");
    void (WINAPI *noghost)(void) = u ? (void (WINAPI *)(void))(void *)GetProcAddress(u, "DisableProcessWindowsGhosting") : NULL;
    if (noghost) noghost();
    return 1;
}

void bootui_open(int splash) {
    if (!splash || config_get_bool("lockstep", 0) || !config_get_bool("bootscreen", 1)) {
        bootui_mark("bring-up (no loading screen)");
        return;
    }
    if (!hook_window()) return;
    // retail's window class erases white: anything that erases the window before the first frame flashes
    SetClassLongPtrA(B.hwnd, GCLP_HBRBACKGROUND, (LONG_PTR)GetStockObject(BLACK_BRUSH));
    B.splash = 1; B.phase = PH_GDI; B.screen = SCR_LOAD;
    _snprintf(B.status, sizeof B.status, "Starting\xe2\x80\xa6");
    show();
    bootui_mark("loading screen up (window %dx%d)", B.w, B.h);
}
void bootui_status(const char *fmt, ...) {
    va_list ap; va_start(ap, fmt); _vsnprintf(B.status, sizeof B.status, fmt, ap); va_end(ap);
    B.status[sizeof B.status - 1] = 0;
    bootui_mark("%s", B.status);
    if (!B.splash || B.modal) return;
    B.anim++;
    B.last_pulse = GetTickCount();
    if (B.screen == SCR_LOAD) show();
}
void bootui_resized(void) { if (B.phase == PH_GDI) show(); }
void bootui_close(void) {
    if (B.phase == PH_OFF) return;
    dev_drop();
    canvas_free();
    B.phase = PH_OFF; B.splash = 0; B.screen = SCR_NONE;
    if (B.hwnd) InvalidateRect(B.hwnd, NULL, TRUE);
}

// ── modal screens (bring-up, before the device) ──────────────────────────────────────────────────────────
typedef struct { WORD buttons; BYTE lt, rt; SHORT lx, ly, rx, ry; } pad_t;
typedef struct { DWORD packet; pad_t pad; } padstate_t;
typedef DWORD (WINAPI *PFN_XGet)(DWORD, padstate_t *);
static PFN_XGet xinput(void) {
    static PFN_XGet get; static int tried;
    if (tried) return get;
    tried = 1;
    static const char *dlls[] = { "xinput1_4.dll", "xinput1_3.dll", "xinput9_1_0.dll" };
    for (unsigned d = 0; d < sizeof dlls / sizeof *dlls && !get; d++) {
        HMODULE x = LoadLibraryA(dlls[d]);
        if (x) get = (PFN_XGet)(void *)GetProcAddress(x, "XInputGetState");
    }
    return get;
}
// Pads: D-pad / left stick move, A / Start choose, B = not now.  A button already down when the screen opens counts
// after its release; the same action from a second device within 60 ms is dropped (Steam mirrors a pad as its own).
static void pad_poll(void) {
    static WORD prev[4]; static DWORD scan[4], last_t; static int last_act; static DWORD opened;
    PFN_XGet get = xinput();
    if (!get) return;
    if (opened != B.modal_t0) { opened = B.modal_t0; for (int i = 0; i < 4; i++) { prev[i] = 0xffff; scan[i] = 0; } }
    for (DWORD i = 0; i < 4; i++) {
        if (prev[i] == 0x7777 && GetTickCount() - scan[i] < 2000) continue;   // an empty slot: rescan every 2 s
        padstate_t st;
        if (get(i, &st) != 0) { prev[i] = 0x7777; scan[i] = GetTickCount(); continue; }
        WORD b = st.pad.buttons & 0xf03f;
        if (st.pad.ly > 16000) b |= 0x0001;
        if (st.pad.ly < -16000) b |= 0x0002;
        if (st.pad.lx < -16000) b |= 0x0004;
        if (st.pad.lx > 16000) b |= 0x0008;
        WORD down = prev[i] == 0x7777 ? 0 : (WORD)(b & ~prev[i]);
        prev[i] = b;
        int act = down & 0x1010 ? 1 : down & 0x2000 ? 2 : down & 0x0005 ? 3 : down & 0x000a ? 4 : 0;
        if (!act) continue;
        DWORD now = GetTickCount();
        if (act == last_act && now - last_t < 60) continue;
        last_act = act; last_t = now;
        ml_log("[boot] pad %lu: %s", (unsigned long)i, act == 1 ? "A" : act == 2 ? "B" : act == 3 ? "up" : "down");
        if (act == 1) choose(B.focus); else if (act == 2) cancel(); else move_focus(act == 3 ? -1 : +1);
    }
}
static void pump(void) {
    MSG msg;
    while (PeekMessageA(&msg, NULL, 0, 0, PM_REMOVE)) {
        if (msg.message == WM_QUIT) { PostQuitMessage((int)msg.wParam); cancel(); return; }
        TranslateMessage(&msg);
        DispatchMessageA(&msg);
    }
}
static int modal(int screen, int focus) {
    if (!hook_window()) return -1;
    int phase0 = B.phase, screen0 = B.screen;
    B.phase = PH_GDI; B.screen = screen; B.focus = focus; B.result = -1; B.down = -1; B.repost_close = 0;
    B.modal = 1; B.modal_t0 = GetTickCount();
    B.cursor_ups = 0;
    while (ShowCursor(TRUE) < 0 && B.cursor_ups < 8) B.cursor_ups++;
    B.cursor_ups++;
    SetForegroundWindow(B.hwnd);
    show();
    while (B.result < 0) {
        pump();
        if (B.result >= 0) break;
        pad_poll();
        if (B.result >= 0) break;
        MsgWaitForMultipleObjects(0, NULL, FALSE, 15, QS_ALLINPUT);
    }
    for (int i = 0; i < B.cursor_ups; i++) ShowCursor(FALSE);
    B.modal = 0;
    B.nbtn = 0;
    B.phase = phase0; B.screen = screen0;
    if (B.phase == PH_GDI) show();
    else { canvas_free(); InvalidateRect(B.hwnd, NULL, TRUE); }
    if (B.repost_close) PostMessageA(B.hwnd, WM_CLOSE, 0, 0);
    return B.result;
}
int bootui_ask(const BootAsk *q) {
    B.ask = *q;
    int r = modal(SCR_ASK, 1);                              // the cursor starts on "Not now"
    return r == 1;
}
void bootui_note(const char *title, const char *body) {
    _snprintf(B.note_title, sizeof B.note_title, "%s", title); B.note_title[sizeof B.note_title - 1] = 0;
    _snprintf(B.note_body, sizeof B.note_body, "%s", body); B.note_body[sizeof B.note_body - 1] = 0;
    modal(SCR_NOTE, 0);
}

static int g_prog_phase0, g_prog_screen0;
void bootui_progress_open(const char *title) {
    if (!hook_window()) return;
    _snprintf(B.prog_title, sizeof B.prog_title, "%s", title); B.prog_title[sizeof B.prog_title - 1] = 0;
    B.prog_text[0] = 0; B.prog_frac = 0;
    g_prog_phase0 = B.phase; g_prog_screen0 = B.screen;
    B.phase = PH_GDI; B.screen = SCR_PROG;
    B.modal = 1; B.result = -1; B.nbtn = 0; B.repost_close = 0;   // input is swallowed (no cancel: a half-run is just redone)
    show();
    pump();
    B.result = -1;
    B.prog_last = GetTickCount();
}
void bootui_progress(double frac, const char *text) {
    if (B.screen != SCR_PROG) return;
    if (frac >= 0) B.prog_frac = frac;
    if (text) { _snprintf(B.prog_text, sizeof B.prog_text, "%s", text); B.prog_text[sizeof B.prog_text - 1] = 0; }
    if (GetTickCount() - B.prog_last < 33 && frac < 1) return;           // repaint at most ~30 times a second
    show();
    pump();
    B.result = -1;
    B.prog_last = GetTickCount();
}
void bootui_progress_close(void) {
    if (B.screen != SCR_PROG) return;
    pump();
    B.modal = 0;
    B.phase = g_prog_phase0; B.screen = g_prog_screen0;
    if (B.phase == PH_GDI) show();
    else { canvas_free(); InvalidateRect(B.hwnd, NULL, TRUE); }
    if (B.repost_close) PostMessageA(B.hwnd, WM_CLOSE, 0, 0);
}

// ── device phase ─────────────────────────────────────────────────────────────────────────────────────────
void bootui_device(void *dev8) {
    bootui_mark("device created");
    if (!B.splash || B.phase != PH_GDI || !dev8) return;
    IDirect3DDevice8 *dev = (IDirect3DDevice8 *)dev8;
    IDirect3DSurface8 *bb = NULL;
    D3DSURFACE_DESC d;
    if (FAILED(IDirect3DDevice8_GetBackBuffer(dev, 0, D3DBACKBUFFER_TYPE_MONO, &bb)) || !bb) return;
    HRESULT hr = IDirect3DSurface8_GetDesc(bb, &d);
    IDirect3DSurface8_Release(bb);
    if (FAILED(hr) || (d.Format != D3DFMT_X8R8G8B8 && d.Format != D3DFMT_A8R8G8B8)) {
        ml_log("[boot] back-buffer format %d: the loading screen stays as painted", FAILED(hr) ? -1 : (int)d.Format);
        return;
    }
    if (FAILED(IDirect3DDevice8_CreateImageSurface(dev, d.Width, d.Height, d.Format, &B.img)) || !B.img) return;
    if (!canvas((int)d.Width, (int)d.Height)) { dev_drop(); return; }
    B.dev = dev; B.tid = GetCurrentThreadId(); B.phase = PH_DEV; B.dev_fail = 0;
    show();
    B.last_pulse = GetTickCount();
}
void bootui_pulse(void) {
    if (B.phase != PH_DEV || B.dev_fail || GetCurrentThreadId() != B.tid) return;
    DWORD now = GetTickCount();
    if (now - B.last_pulse < 100) return;
    B.last_pulse = now;
    B.anim++;
    show();
}
void bootui_first_scene(void) {
    static int seen;
    if (seen) return;
    seen = 1;
    bootui_mark("the game's first frame");
    dev_drop();
    canvas_free();
    B.phase = PH_OFF; B.splash = 0; B.screen = SCR_NONE;
}
