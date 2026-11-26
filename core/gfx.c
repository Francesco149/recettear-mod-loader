// core/gfx.c — graphics settings → window, game-size globals, present params.  See gfx.h.
#define CINTERFACE
#include <windows.h>
#include <d3d8.h>
#include <stdint.h>
#include <string.h>
#include <stdio.h>
#include <stdlib.h>

#include "gfx.h"
#include "config.h"
#include "loader_internal.h"

#define DAT_HWND     0x73dfc7cu
#define DAT_SCREEN_W 0x5cbc04u
#define DAT_SCREEN_H 0x5cbc08u
#define DAT_WINMODE  0x438b164u   // recet.ini winmode: 1 = windowed, else fullscreen

GfxCfg g_gfx;

static int str_is(const char *s, const char *v) { return s && !_stricmp(s, v); }

static void monitor_rect(HWND h, RECT *r) {
    MONITORINFO mi; memset(&mi, 0, sizeof mi); mi.cbSize = sizeof mi;
    HMONITOR m = MonitorFromWindow(h, MONITOR_DEFAULTTOPRIMARY);
    if (m && GetMonitorInfoA(m, &mi)) *r = mi.rcMonitor;
    else SetRect(r, 0, 0, GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN));
}

static void apply_window(HWND h) {
    if (!h || !IsWindow(h)) { ml_log("[gfx] no game window — window left as retail made it"); return; }
    LONG style = GetWindowLongA(h, GWL_STYLE);
    if (g_gfx.display == GFX_WINDOWED) {
        if (!g_gfx.menubar && GetMenu(h)) SetMenu(h, NULL);
        if (!(style & WS_CAPTION)) {   // retail fullscreen window turned windowed
            style = (style & ~WS_POPUP) | WS_OVERLAPPEDWINDOW;
            SetWindowLongA(h, GWL_STYLE, style);
        }
        RECT r = { 0, 0, g_gfx.out_w, g_gfx.out_h };
        AdjustWindowRectEx(&r, (DWORD)style, GetMenu(h) != NULL, (DWORD)GetWindowLongA(h, GWL_EXSTYLE));
        int ww = r.right - r.left, wh = r.bottom - r.top;
        RECT mon; monitor_rect(h, &mon);
        RECT cur; GetWindowRect(h, &cur);
        int x = cur.left, y = cur.top;
        if (x + ww > mon.right || y + wh > mon.bottom || x < mon.left || y < mon.top) {   // keep it on screen
            x = mon.left + ((mon.right - mon.left) - ww) / 2; y = mon.top + ((mon.bottom - mon.top) - wh) / 2;
            if (x < mon.left) x = mon.left;
            if (y < mon.top) y = mon.top;
        }
        SetWindowPos(h, NULL, x, y, ww, wh, SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
    } else {   // borderless / exclusive: a popup covering the monitor (exclusive: the mode's size at its origin)
        if (GetMenu(h)) SetMenu(h, NULL);
        style = (style & ~(WS_OVERLAPPEDWINDOW | WS_CAPTION | WS_THICKFRAME)) | WS_POPUP | WS_VISIBLE;
        SetWindowLongA(h, GWL_STYLE, style);
        RECT mon; monitor_rect(h, &mon);
        int w = g_gfx.display == GFX_BORDERLESS ? mon.right - mon.left : g_gfx.out_w;
        int hh = g_gfx.display == GFX_BORDERLESS ? mon.bottom - mon.top : g_gfx.out_h;
        SetWindowPos(h, HWND_TOP, mon.left, mon.top, w, hh, SWP_NOACTIVATE | SWP_FRAMECHANGED);
    }
    RECT c; GetClientRect(h, &c);
    ml_log("[gfx] window: style 0x%08lx menu %d client %ldx%ld", (unsigned long)GetWindowLongA(h, GWL_STYLE),
           GetMenu(h) != NULL, c.right - c.left, c.bottom - c.top);
}

static float g_want_aspect;   // 0 = 4:3 (retail), < 0 = fill the output, else W/H

static float parse_aspect(const char *a) {
    if (!a || !*a || str_is(a, "4:3") || str_is(a, "retail")) return 0;
    if (str_is(a, "fill") || str_is(a, "auto")) return -1;
    float w = 0, h = 0;
    if (sscanf(a, "%f:%f", &w, &h) == 2 && w > 0 && h > 0) return w / h;
    return (float)atof(a) > 0 ? (float)atof(a) : 0;
}

// the picture inside the output (4:3 or wider) + the game buffer
static void geometry(int ow, int oh) {
    g_gfx.out_w = ow; g_gfx.out_h = oh;
    float a = g_want_aspect < 0 ? (float)ow / (float)oh : g_want_aspect;
    if (a > 4.0f) a = 4.0f;
    int wide = a > 4.0f / 3.0f + 1e-3f;
    g_gfx.base_h = oh;
    g_gfx.base_w = wide ? (int)(oh * a + 0.5f) : oh * 4 / 3;
    if (g_gfx.base_w > ow) { g_gfx.base_w = ow; g_gfx.base_h = wide ? (int)(ow / a + 0.5f) : ow * 3 / 4; }
    g_gfx.off_x = (ow - g_gfx.base_w) / 2;
    g_gfx.off_y = (oh - g_gfx.base_h) / 2;
    if (g_gfx.backend != 9) {   // no letterbox / scale without our own back buffer: the output IS the game buffer
        g_gfx.out_w = g_gfx.base_w; g_gfx.out_h = g_gfx.base_h; g_gfx.off_x = g_gfx.off_y = 0;
    }
    g_gfx.game_w = g_gfx.base_w * g_gfx.scale;
    g_gfx.game_h = g_gfx.base_h * g_gfx.scale;
    g_gfx.view_w = wide ? g_gfx.game_h * 4 / 3 : g_gfx.game_w;
    if (g_gfx.view_w > g_gfx.game_w) g_gfx.view_w = g_gfx.game_w;
    g_gfx.aspect = (float)g_gfx.game_w / (float)g_gfx.game_h;
}

void gfx_bringup(int backend9) {
    memset(&g_gfx, 0, sizeof g_gfx);
    HWND h = (HWND)(uintptr_t)*(volatile uint32_t *)DAT_HWND;
    g_gfx.backend = backend9 ? 9 : 8;
    g_gfx.retail_w = (int)*(volatile uint32_t *)DAT_SCREEN_W;
    g_gfx.retail_h = (int)*(volatile uint32_t *)DAT_SCREEN_H;
    g_gfx.retail_windowed = *(volatile uint32_t *)DAT_WINMODE == 1;
    if (g_gfx.retail_w <= 0 || g_gfx.retail_h <= 0) { g_gfx.retail_w = 640; g_gfx.retail_h = 480; }

    const char *d = config_get_str("display", "retail");
    g_gfx.display = str_is(d, "windowed") ? GFX_WINDOWED : str_is(d, "borderless") ? GFX_BORDERLESS
                  : str_is(d, "exclusive") || str_is(d, "fullscreen") ? GFX_EXCLUSIVE : GFX_RETAIL;
    int touched = g_gfx.display != GFX_RETAIL;
    if (g_gfx.display == GFX_RETAIL) g_gfx.display = g_gfx.retail_windowed ? GFX_WINDOWED : GFX_EXCLUSIVE;
    if (!backend9 && g_gfx.display == GFX_BORDERLESS) {
        ml_log("[gfx] borderless needs backend=d3d9 (letterbox) — d3d8 stretches the 4:3 frame to the monitor");
    }

    int w = config_get_int("width", 0), hh = config_get_int("height", 0);
    if (w > 0 && hh > 0) { g_gfx.out_w = w; g_gfx.out_h = hh; touched = 1; }
    else if (g_gfx.display == GFX_BORDERLESS) {
        RECT mon; monitor_rect(h, &mon); g_gfx.out_w = mon.right - mon.left; g_gfx.out_h = mon.bottom - mon.top;
    } else if (g_gfx.display == GFX_EXCLUSIVE && touched) {
        DEVMODEA dm; memset(&dm, 0, sizeof dm); dm.dmSize = sizeof dm;
        if (EnumDisplaySettingsA(NULL, ENUM_CURRENT_SETTINGS, &dm)) { g_gfx.out_w = (int)dm.dmPelsWidth; g_gfx.out_h = (int)dm.dmPelsHeight; }
        else { g_gfx.out_w = g_gfx.retail_w; g_gfx.out_h = g_gfx.retail_h; }
    } else { g_gfx.out_w = g_gfx.retail_w; g_gfx.out_h = g_gfx.retail_h; }

    g_gfx.scale = backend9 ? config_get_int("scale", 1) : 1;
    if (g_gfx.scale < 1) g_gfx.scale = 1;
    if (g_gfx.scale > 4) g_gfx.scale = 4;
    if (!backend9 && config_get_int("scale", 1) != 1) ml_log("[gfx] scale needs backend=d3d9 — ignored");
    g_want_aspect = parse_aspect(config_get_str("aspect", "4:3"));
    geometry(g_gfx.out_w, g_gfx.out_h);

    const char *v = config_get_str("vsync", "retail");
    g_gfx.vsync = str_is(v, "on") || str_is(v, "1") ? 1 : str_is(v, "off") || str_is(v, "0") ? 0
                : g_gfx.display == GFX_EXCLUSIVE;
    g_gfx.refresh = config_get_int("refresh", 0);
    g_gfx.depth24 = backend9 && !str_is(config_get_str("depth", "d24s8"), "retail");
    g_gfx.menubar = config_get_bool("menubar", 0);
    g_gfx.overlay = backend9 && config_get_bool("overlay", 1);

    // retail's window is untouched when nothing asks for a change (pure retail = identical window)
    if (touched || !g_gfx.menubar || g_gfx.scale != 1) {
        apply_window(h);
        RECT c;
        if (g_gfx.display == GFX_WINDOWED && h && GetClientRect(h, &c) &&
            (c.right - c.left < g_gfx.out_w || c.bottom - c.top < g_gfx.out_h) && c.right > 0 && c.bottom > 0) {
            // Windows caps a window at the screen (WM_GETMINMAXINFO): a monitor-sized client can't exist with a
            // frame.  Follow the real client so nothing gets stretched (borderless is the full-monitor mode).
            ml_log("[gfx] windowed %dx%d doesn't fit the screen — output follows the client %ldx%ld (use display=borderless)",
                   g_gfx.out_w, g_gfx.out_h, c.right - c.left, c.bottom - c.top);
            geometry(c.right - c.left, c.bottom - c.top);
        }
    }
    ml_log("[gfx] backend d3d%d display %s output %dx%d picture %dx%d @(%d,%d) scale %d -> game %dx%d view %d vsync %d "
           "refresh %d depth %s (retail %dx%d %s)", g_gfx.backend,
           g_gfx.display == GFX_WINDOWED ? "windowed" : g_gfx.display == GFX_BORDERLESS ? "borderless" : "exclusive",
           g_gfx.out_w, g_gfx.out_h, g_gfx.base_w, g_gfx.base_h, g_gfx.off_x, g_gfx.off_y, g_gfx.scale, g_gfx.game_w,
           g_gfx.game_h, g_gfx.view_w, g_gfx.vsync, g_gfx.refresh, g_gfx.depth24 ? "D24S8" : "retail",
           g_gfx.retail_w, g_gfx.retail_h, g_gfx.retail_windowed ? "windowed" : "fullscreen");

    *(volatile uint32_t *)DAT_SCREEN_W = (uint32_t)g_gfx.view_w;
    *(volatile uint32_t *)DAT_SCREEN_H = (uint32_t)g_gfx.game_h;
}

void gfx_fix_pp8(void *p) {
    D3DPRESENT_PARAMETERS *pp = (D3DPRESENT_PARAMETERS *)p;
    if (!pp || !g_gfx.backend) return;
    pp->BackBufferWidth = (UINT)g_gfx.game_w;
    pp->BackBufferHeight = (UINT)g_gfx.game_h;
    if (g_gfx.backend == 9) {
        // the shim builds the real params; the D3D8 view stays a plain windowed device of the game's size
        pp->Windowed = TRUE;
        pp->SwapEffect = D3DSWAPEFFECT_DISCARD;
        pp->FullScreen_RefreshRateInHz = 0;
        pp->FullScreen_PresentationInterval = D3DPRESENT_INTERVAL_DEFAULT;
        if (pp->BackBufferFormat == D3DFMT_UNKNOWN) pp->BackBufferFormat = D3DFMT_X8R8G8B8;
        return;
    }
    if (g_gfx.display == GFX_EXCLUSIVE) {
        pp->Windowed = FALSE;
        if (pp->BackBufferFormat == D3DFMT_UNKNOWN) pp->BackBufferFormat = D3DFMT_X8R8G8B8;
        pp->FullScreen_RefreshRateInHz = (UINT)g_gfx.refresh;
        pp->FullScreen_PresentationInterval = g_gfx.vsync ? D3DPRESENT_INTERVAL_ONE : D3DPRESENT_INTERVAL_IMMEDIATE;
    } else {
        pp->Windowed = TRUE;
        pp->FullScreen_RefreshRateInHz = 0;
        pp->FullScreen_PresentationInterval = D3DPRESENT_INTERVAL_DEFAULT;   // D3D8 windowed: must be DEFAULT
        if (pp->SwapEffect == D3DSWAPEFFECT_COPY_VSYNC && !g_gfx.vsync) pp->SwapEffect = D3DSWAPEFFECT_DISCARD;
        if (g_gfx.vsync) pp->SwapEffect = D3DSWAPEFFECT_COPY_VSYNC;            // D3D8's windowed vsync
    }
}
