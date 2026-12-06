// core/input.c — the input layer.  See input.h.
#include "input.h"
#include "callsite.h"
#include "config.h"
#include "executor.h"
#include "lockstep.h"
#include "mem.h"
#include "loader_internal.h"
#include "overlay.h"

#include <windows.h>
#include <string.h>
#include <math.h>

#include "lua.h"
#include "lauxlib.h"

#define VA_INPUT    0x47b73cu
#define DAT_MASK    0x73dddd0u
#define DAT_HWND    0x73dfc7cu

static uintptr_t g_site;
static HWND      g_hwnd;
static WNDPROC   g_orig;
static int       g_keepactive;

// key state: down[vk] live; acc = went down since the last frame begin; pressed = latched for this frame
static uint8_t g_down[256], g_acc[256], g_pressed[256];
static int g_mx, g_my, g_mbtn, g_acc_dx, g_acc_dy, g_acc_wheel, g_dx, g_dy, g_wheel, g_captured;
static uint16_t g_real, g_final, g_consume, g_inject;
static uint8_t  g_block[256];   // keys whose retail bindings are cut at the poll while held (mod.input.block)
static int      g_nblock;

// retail's bindings (recet.ini padNM / skillNM): 2 controllers × 14 shorts at 0x438cce8 (stride 0x1c); a value 1..40 is
// a keyboard key = DIK table 0x5cbc2f[value]; slot → mask bit (openrecet winmain-and-bootstrap.md "Input poll")
#define DAT_BIND 0x438cce8u
#define DAT_DIK  0x5cbc2fu
static const uint16_t SLOTBIT[14] = { 0x4, 0x1, 0x8, 0x2, 0x10, 0x20, 0x40, 0x80, 0x100, 0x200, 0x400, 0x800, 0x1000, 0x2000 };
static uint16_t blocked_bits(void) {
    if (!g_nblock) return 0;
    int fg = GetForegroundWindow() == g_hwnd;   // DirectInput (FOREGROUND) reads keys only then
    uint16_t bits = 0;
    for (int vk = 1; vk < 256; vk++) {
        if (!g_block[vk] || !(g_down[vk] || (fg && (GetAsyncKeyState(vk) & 0x8000)))) continue;
        UINT scan = MapVirtualKeyA((UINT)vk, 0);   // MAPVK_VK_TO_VSC = the DIK code for the main block
        for (int c = 0; c < 2; c++)
            for (int k = 0; k < 14; k++) {
                int16_t b = *(volatile int16_t *)(DAT_BIND + c * 0x1c + 2 * k);
                if (b >= 1 && b <= 40 && *(volatile uint8_t *)(DAT_DIK + b) == scan) bits |= SLOTBIT[k];
            }
    }
    return bits;
}

uint16_t  input_real_mask(void) { return g_real; }
void      input_consume(uint16_t b) { g_consume |= b; }
void      input_inject(uint16_t b)  { g_inject |= b; }
uintptr_t input_site(void) { return g_site; }
void     *input_hwnd(void) { return g_hwnd; }

static void clip_to_client(int on) {
    if (!on) { ClipCursor(NULL); return; }
    RECT r; GetClientRect(g_hwnd, &r);
    POINT a = { r.left, r.top }, b = { r.right, r.bottom };
    ClientToScreen(g_hwnd, &a); ClientToScreen(g_hwnd, &b);
    RECT s = { a.x, a.y, b.x, b.y };
    ClipCursor(&s);
}

static LRESULT CALLBACK wndproc(HWND h, UINT m, WPARAM w, LPARAM l) {
    if (overlay_wndproc(h, m, (uintptr_t)w, (intptr_t)l)) return 0;
    switch (m) {
    case WM_KEYDOWN: case WM_SYSKEYDOWN:
        if (w < 256) { if (!(l & 0x40000000)) g_acc[w] = 1; g_down[w] = 1; }
        if (w == VK_ESCAPE && !(l & 0x40000000)) ls_note_esc();
        break;
    case WM_KEYUP: case WM_SYSKEYUP:
        if (w < 256) g_down[w] = 0;
        break;
    case WM_MOUSEMOVE:
        if (!g_captured) {
            int x = (short)LOWORD(l), y = (short)HIWORD(l);
            g_acc_dx += x - g_mx; g_acc_dy += y - g_my; g_mx = x; g_my = y;
        }
        break;
    case WM_LBUTTONDOWN: g_mbtn |= 1; g_acc[VK_LBUTTON] = 1; break;
    case WM_LBUTTONUP:   g_mbtn &= ~1; break;
    case WM_RBUTTONDOWN: g_mbtn |= 2; g_acc[VK_RBUTTON] = 1; break;
    case WM_RBUTTONUP:   g_mbtn &= ~2; break;
    case WM_MBUTTONDOWN: g_mbtn |= 4; g_acc[VK_MBUTTON] = 1; break;
    case WM_MBUTTONUP:   g_mbtn &= ~4; break;
    case WM_MOUSEWHEEL:  g_acc_wheel += (short)HIWORD(w) / WHEEL_DELTA; break;
    case WM_INPUT: {
        RAWINPUT ri; UINT n = sizeof ri;
        if (g_captured && GetRawInputData((HRAWINPUT)l, RID_INPUT, &ri, &n, sizeof(RAWINPUTHEADER)) != (UINT)-1 &&
            ri.header.dwType == RIM_TYPEMOUSE && !(ri.data.mouse.usFlags & MOUSE_MOVE_ABSOLUTE)) {
            g_acc_dx += ri.data.mouse.lLastX; g_acc_dy += ri.data.mouse.lLastY;
        }
        break;
    }
    case WM_ACTIVATE:
        if (g_keepactive && LOWORD(w) == WA_INACTIVE) w = MAKEWPARAM(WA_ACTIVE, 0);
        if (g_captured && LOWORD(w) == WA_INACTIVE) clip_to_client(0);
        break;
    case WM_ACTIVATEAPP:
        if (g_keepactive && !w) w = TRUE;
        break;
    case WM_KILLFOCUS:
        memset(g_down, 0, sizeof g_down); g_mbtn = 0;
        if (g_keepactive) return 0;   // retail never sees it (its focus handling stays "active")
        break;
    }
    return CallWindowProcA(g_orig, h, m, w, l);
}

static unsigned g_tick;   // input ticks seen (the gamepad poll caches per tick)

void input_frame_begin(void) {
    g_tick++;
    memcpy(g_pressed, g_acc, sizeof g_pressed); memset(g_acc, 0, sizeof g_acc);
    g_dx = g_acc_dx; g_dy = g_acc_dy; g_wheel = g_acc_wheel; g_acc_dx = g_acc_dy = g_acc_wheel = 0;
    if (g_captured && GetForegroundWindow() == g_hwnd) clip_to_client(1);
}

// the poll's call site.  pre: lockstep replay supplies the mask instead of the devices (skip).
static int poll_pre(uint32_t *regs, void *u) {
    (void)u;
    uint16_t m;
    if (ls_replay_mask(&m)) {
        *(volatile uint16_t *)DAT_MASK = m;
        *(volatile uint16_t *)(DAT_MASK + 42) = 0;
        regs[RML_R_EAX] = 0;
        return 1;
    }
    return 0;
}
static void poll_post(uint32_t *regs, void *u) {
    (void)regs; (void)u;
    input_frame_begin();   // the game's input tick: latch key edges / mouse deltas / wheel for this tick's readers
    g_real = *(volatile uint16_t *)DAT_MASK;
    // a blocked key's own bindings never reach the game: cut here, on the poll DirectInput just read (a consume()
    // from the tick would land one poll late — the first press of W would still open retail's pause menu)
    uint16_t bb = blocked_bits();
    if (bb) { g_real &= (uint16_t)~bb; *(volatile uint16_t *)DAT_MASK = g_real; }
    ls_record_mask(g_real);
    if (overlay_wants_keys()) g_consume = 0xffff;   // typing into the dev overlay doesn't drive the game
    uint16_t f = (uint16_t)((g_real & ~g_consume) | g_inject);
    if (f != g_real) *(volatile uint16_t *)DAT_MASK = f;
    g_final = f;
    g_consume = g_inject = 0;
}

int input_bringup(void) {
    g_keepactive = config_get_bool("keepactive", 0) || ls_active();
    g_site = cs_unique_site(VA_INPUT);
    if (!g_site || !cs_add_c(g_site, poll_pre, poll_post, NULL, -100)) {
        ml_log("[input] poll call site not found — pad filter off"); g_site = 0;
    }
    g_hwnd = (HWND)(uintptr_t)*(volatile uint32_t *)DAT_HWND;
    if (!g_hwnd || !IsWindow(g_hwnd)) { ml_log("[input] no game window yet — WndProc not subclassed"); return 0; }
    g_orig = (WNDPROC)(LONG_PTR)SetWindowLongA(g_hwnd, GWL_WNDPROC, (LONG)(LONG_PTR)wndproc);
    ml_log("[input] WndProc subclassed (hwnd %p), poll site 0x%08x, keepactive=%d", (void *)g_hwnd, (unsigned)g_site, g_keepactive);
    return 1;
}

// ── Lua ──────────────────────────────────────────────────────────────────────
static int l_key(lua_State *L)     { int vk = (int)luaL_checkinteger(L, 1); lua_pushboolean(L, vk >= 0 && vk < 256 && g_down[vk]); return 1; }
static int l_pressed(lua_State *L) { int vk = (int)luaL_checkinteger(L, 1); lua_pushboolean(L, vk >= 0 && vk < 256 && g_pressed[vk]); return 1; }
static int l_mouse(lua_State *L) {
    lua_newtable(L);
    lua_pushinteger(L, g_mx); lua_setfield(L, -2, "x");
    lua_pushinteger(L, g_my); lua_setfield(L, -2, "y");
    lua_pushinteger(L, g_dx); lua_setfield(L, -2, "dx");
    lua_pushinteger(L, g_dy); lua_setfield(L, -2, "dy");
    lua_pushinteger(L, g_mbtn); lua_setfield(L, -2, "buttons");
    lua_pushinteger(L, g_wheel); lua_setfield(L, -2, "wheel");
    return 1;
}
// mod.input.mouse_pending() -> {dx, dy}: raw / cursor motion since the last input tick latched it (S10.1: a camera
// sampled per display refresh adds it to what mouse() gave this tick)
static int l_mouse_pending(lua_State *L) {
    lua_newtable(L);
    lua_pushinteger(L, g_acc_dx); lua_setfield(L, -2, "dx");
    lua_pushinteger(L, g_acc_dy); lua_setfield(L, -2, "dy");
    return 1;
}
static int l_capture(lua_State *L) {
    int on = lua_toboolean(L, 1);
    if (on == g_captured || !g_hwnd) { lua_pushboolean(L, g_captured); return 1; }
    RAWINPUTDEVICE rid = { 1, 2, on ? 0 : RIDEV_REMOVE, on ? g_hwnd : NULL };   // generic desktop / mouse
    RegisterRawInputDevices(&rid, 1, sizeof rid);
    ShowCursor(on ? FALSE : TRUE);
    clip_to_client(on);
    g_captured = on;
    lua_pushboolean(L, g_captured);
    return 1;
}
static int l_block(lua_State *L) {
    int vk = (int)luaL_checkinteger(L, 1), on = lua_isnoneornil(L, 2) ? 1 : lua_toboolean(L, 2);
    if (vk > 0 && vk < 256 && g_block[vk] != (uint8_t)on) { g_block[vk] = (uint8_t)on; g_nblock += on ? 1 : -1; }
    return 0;
}
static int l_pad(lua_State *L)     { lua_pushinteger(L, g_real); return 1; }
static int l_mask(lua_State *L)    { lua_pushinteger(L, g_final); return 1; }
static int l_consume(lua_State *L) { input_consume((uint16_t)luaL_checkinteger(L, 1)); return 0; }
static int l_inject(lua_State *L)  { input_inject((uint16_t)luaL_checkinteger(L, 1)); return 0; }


// ── XInput pad (API 1.18): mod.input.gamepad() — retail reads pads through DirectInput (left stick + POV + 16 buttons,
// no right stick, no triggers); a camera mod wants the rest.  XInput sees Steam Input's virtual pad (the Deck's
// controls under Proton) and Xbox pads on Windows.  Polled lazily: only on a tick where a mod asks, once per tick.
// Native XInputGetState on an empty slot is slow (ms): with no pad, slots are rescanned every 2 s, else only the
// connected one.  Deadzones: XInput's own (stick radial 7849 / 8689, trigger 30), rescaled to 0..1.
typedef struct { WORD buttons; BYTE lt, rt; SHORT lx, ly, rx, ry; } xpad_t;
typedef struct { DWORD packet; xpad_t pad; } xstate_t;
typedef DWORD (WINAPI *PFN_XGetState)(DWORD, xstate_t *);
static PFN_XGetState g_xget;
static int      g_xtried, g_xslot = -1, g_xok;
static unsigned g_xtick = ~0u;
static DWORD    g_xscan;
static xpad_t   g_xpad;
static WORD     g_xprev, g_xpressed;

static void xinput_poll(void) {
    if (g_xtick == g_tick) return;
    g_xtick = g_tick;
    if (!g_xtried) {
        g_xtried = 1;
        static const char *dlls[] = { "xinput1_4.dll", "xinput1_3.dll", "xinput9_1_0.dll" };
        for (unsigned d = 0; d < sizeof dlls / sizeof *dlls && !g_xget; d++) {
            HMODULE x = LoadLibraryA(dlls[d]);
            if (x) g_xget = (PFN_XGetState)(void *)GetProcAddress(x, "XInputGetState");
            if (g_xget) ml_log("[input] gamepad: XInput via %s", dlls[d]);
        }
        if (!g_xget) ml_log("[input] gamepad: no XInput DLL");
    }
    g_xok = 0;
    if (!g_xget) return;
    xstate_t st;
    if (g_xslot >= 0 && g_xget((DWORD)g_xslot, &st) == 0) g_xok = 1;
    else {
        if (g_xslot >= 0) { ml_log("[input] gamepad: pad %d gone", g_xslot); g_xslot = -1; g_xscan = GetTickCount(); }
        else if (g_xscan && GetTickCount() - g_xscan < 2000) return;
        g_xscan = GetTickCount();
        for (int i = 0; i < 4 && !g_xok; i++)
            if (g_xget((DWORD)i, &st) == 0) { g_xslot = i; g_xok = 1; ml_log("[input] gamepad: pad %d", i); }
        if (!g_xok) return;
    }
    // DirectInput (FOREGROUND) feeds retail only while the game has the focus: the pad does the same unless keepactive
    if (!g_keepactive && GetForegroundWindow() != g_hwnd) memset(&st.pad, 0, sizeof st.pad);
    g_xpad = st.pad;
    g_xpressed = (WORD)(st.pad.buttons & ~g_xprev);
    g_xprev = st.pad.buttons;
}
static void stick(lua_State *L, int x, int y, int dz, const char *nx, const char *ny) {
    double fx = x / 32767.0, fy = y / 32767.0, m = sqrt(fx * fx + fy * fy), d = dz / 32767.0;
    if (m <= d) fx = fy = 0;
    else { double k = (m > 1 ? 1 : m) - d; k /= (1 - d) * m; fx *= k; fy *= k; }
    lua_pushnumber(L, fx); lua_setfield(L, -2, nx);
    lua_pushnumber(L, fy); lua_setfield(L, -2, ny);
}
static double trig(int v) { return v <= 30 ? 0 : (v - 30) / 225.0; }
// mod.input.gamepad() -> nil (no XInput pad) | {lx, ly, rx, ry (-1..1, up = +), lt, rt (0..1), buttons, pressed
// (went down this tick; bits = mod.input.XPAD), slot}
static int l_gamepad(lua_State *L) {
    xinput_poll();
    if (!g_xok) { lua_pushnil(L); return 1; }
    lua_createtable(L, 0, 9);
    stick(L, g_xpad.lx, g_xpad.ly, 7849, "lx", "ly");
    stick(L, g_xpad.rx, g_xpad.ry, 8689, "rx", "ry");
    lua_pushnumber(L, trig(g_xpad.lt)); lua_setfield(L, -2, "lt");
    lua_pushnumber(L, trig(g_xpad.rt)); lua_setfield(L, -2, "rt");
    lua_pushinteger(L, g_xpad.buttons); lua_setfield(L, -2, "buttons");
    lua_pushinteger(L, g_xpressed); lua_setfield(L, -2, "pressed");
    lua_pushinteger(L, g_xslot); lua_setfield(L, -2, "slot");
    return 1;
}

static int g_ref = LUA_NOREF;
void input_install_lua(lua_State *L) {
    lua_newtable(L);
    lua_pushcfunction(L, l_key);     lua_setfield(L, -2, "key");
    lua_pushcfunction(L, l_pressed); lua_setfield(L, -2, "pressed");
    lua_pushcfunction(L, l_mouse);   lua_setfield(L, -2, "mouse");
    lua_pushcfunction(L, l_mouse_pending); lua_setfield(L, -2, "mouse_pending");
    lua_pushcfunction(L, l_capture); lua_setfield(L, -2, "capture");
    lua_pushcfunction(L, l_pad);     lua_setfield(L, -2, "pad");
    lua_pushcfunction(L, l_mask);    lua_setfield(L, -2, "mask");
    lua_pushcfunction(L, l_consume); lua_setfield(L, -2, "consume");
    lua_pushcfunction(L, l_inject);  lua_setfield(L, -2, "inject");
    lua_pushcfunction(L, l_block);   lua_setfield(L, -2, "block");
    lua_pushcfunction(L, l_gamepad); lua_setfield(L, -2, "gamepad");
    static const struct { const char *n; int v; } XPAD[] = {
        { "UP", 0x1 }, { "DOWN", 0x2 }, { "LEFT", 0x4 }, { "RIGHT", 0x8 }, { "START", 0x10 }, { "BACK", 0x20 },
        { "LS", 0x40 }, { "RS", 0x80 }, { "LB", 0x100 }, { "RB", 0x200 }, { "A", 0x1000 }, { "B", 0x2000 },
        { "X", 0x4000 }, { "Y", 0x8000 } };
    lua_newtable(L);
    for (unsigned i = 0; i < sizeof XPAD / sizeof XPAD[0]; i++) { lua_pushinteger(L, XPAD[i].v); lua_setfield(L, -2, XPAD[i].n); }
    lua_setfield(L, -2, "XPAD");
    static const struct { const char *n; int v; } PAD[] = {
        { "R", 0x1 }, { "L", 0x2 }, { "U", 0x4 }, { "D", 0x8 }, { "A", 0x10 }, { "B", 0x20 }, { "C", 0x40 },
        { "X", 0x80 }, { "Y", 0x100 }, { "S1", 0x200 }, { "S2", 0x400 }, { "S3", 0x800 }, { "S4", 0x1000 }, { "S5", 0x2000 } };
    lua_newtable(L);
    for (unsigned i = 0; i < sizeof PAD / sizeof PAD[0]; i++) { lua_pushinteger(L, PAD[i].v); lua_setfield(L, -2, PAD[i].n); }
    lua_setfield(L, -2, "PAD");
    g_ref = luaL_ref(L, LUA_REGISTRYINDEX);
}
void input_push_lua(lua_State *L) { lua_rawgeti(L, LUA_REGISTRYINDEX, g_ref); }
