// core/setup.c — first-time setup for mods: the source-game check, the consent dialog, the progress window.
// See setup.h for the model.  Ported from sotes-mod-loader core/setup.c (api 1.11 + 0.1.2's needs_steam_app); the boot
// gate is gone (bring-up already runs on the game's main thread, before its first device), and needs_steam_app /
// needs_dir / needs_marker take lists (several Steam apps of one game: the first one found wins).
#include "loader_internal.h"
#include "setup.h"
#include "config.h"
#include "lua_host.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>

#include "lua.h"
#include "lauxlib.h"

// ── a tiny mod.toml reader: [section] key = value (quoted or bare; arrays returned raw) ──────────────────
static void trim(char *s) {
    char *p = s;
    while (*p && isspace((unsigned char)*p)) p++;
    if (p != s) memmove(s, p, strlen(p) + 1);
    size_t n = strlen(s);
    while (n && isspace((unsigned char)s[n - 1])) s[--n] = 0;
}
static int toml_get(const char *path, const char *section, const char *key, char *out, size_t n) {
    FILE *f = fopen(path, "r");
    out[0] = 0;
    if (!f) return 0;
    char line[2048], want[80];
    _snprintf(want, sizeof want, "[%s]", section);
    int in = 0, found = 0;
    while (fgets(line, sizeof line, f)) {
        trim(line);
        if (line[0] == '#' || !line[0]) continue;
        if (line[0] == '[' && line[1] != '"' && !isdigit((unsigned char)line[1])) {
            char *h = strchr(line, '#');
            if (h) { *h = 0; trim(line); }
            in = strcmp(line, want) == 0;
            continue;
        }
        if (!in) continue;
        char *eq = strchr(line, '=');
        if (!eq) continue;
        *eq = 0;
        char k[80]; _snprintf(k, sizeof k, "%s", line); k[sizeof k - 1] = 0; trim(k);
        if (strcmp(k, key) != 0) continue;
        char *v = eq + 1;
        trim(v);
        if (*v == '"') {                       // "…" with \" and \n escapes
            size_t o = 0;
            for (v++; *v && *v != '"' && o + 1 < n; v++) {
                if (*v == '\\' && v[1]) { v++; out[o++] = *v == 'n' ? '\n' : *v; }
                else out[o++] = *v;
            }
            out[o] = 0;
        } else {                               // bare value or [array] (raw; a '#' outside quotes ends it)
            int q = 0;
            for (char *c = v; *c; c++) {
                if (*c == '"') q = !q;
                else if (*c == '#' && !q) { *c = 0; break; }
            }
            trim(v);
            _snprintf(out, n, "%s", v);
            out[n - 1] = 0;
        }
        found = 1;
        break;
    }
    fclose(f);
    return found;
}
// A value or a [list] → items (quotes stripped).  Returns the count (0 = empty / absent).
#define LIST_MAX 8
static int toml_list(const char *raw, char items[LIST_MAX][160]) {
    int n = 0;
    const char *p = raw;
    while (isspace((unsigned char)*p)) p++;
    if (*p != '[') {
        if (!*p) return 0;
        _snprintf(items[0], 160, "%s", p); items[0][159] = 0;
        return 1;
    }
    p++;
    while (*p && *p != ']' && n < LIST_MAX) {
        while (*p == ',' || isspace((unsigned char)*p)) p++;
        if (!*p || *p == ']') break;
        char *o = items[n];
        size_t k = 0;
        if (*p == '"') {
            for (p++; *p && *p != '"'; p++) {
                if (*p == '\\' && p[1]) p++;
                if (k + 1 < 160) o[k++] = *p;
            }
            if (*p == '"') p++;
        } else {
            while (*p && *p != ',' && *p != ']') { if (k + 1 < 160) o[k++] = *p; p++; }
        }
        o[k] = 0;
        trim(o);
        n++;
    }
    return n;
}

// ── state: <game>\mod_data\<name>\setup.state = "version=<v>" ────────────────────────────────────────────
void setup_data_dir(const char *name, char *out, unsigned n) { _snprintf(out, n, "%smod_data\\%s\\", g_gamedir, name); out[n - 1] = 0; }
static void setup_version(const char *dir, char *out, size_t n) {
    char tp[MAX_PATH];
    _snprintf(tp, MAX_PATH, "%s\\mod.toml", dir);
    if (!toml_get(tp, "setup", "version", out, n) || !out[0]) _snprintf(out, n, "1");
}
static int has_setup(const char *dir) {
    char p[MAX_PATH];
    _snprintf(p, MAX_PATH, "%s\\setup.lua", dir);
    return GetFileAttributesA(p) != INVALID_FILE_ATTRIBUTES;
}
static int state_matches(const char *name, const char *version) {
    char p[MAX_PATH], line[128] = "";
    setup_data_dir(name, p, MAX_PATH);
    strncat(p, "setup.state", MAX_PATH - strlen(p) - 1);
    FILE *f = fopen(p, "r");
    if (!f) return 0;
    if (!fgets(line, sizeof line, f)) line[0] = 0;
    fclose(f);
    trim(line);
    return strncmp(line, "version=", 8) == 0 && strcmp(line + 8, version) == 0;
}
int setup_is_done(const char *name, const char *dir) {
    if (!has_setup(dir)) return 1;
    char v[64];
    setup_version(dir, v, sizeof v);
    return state_matches(name, v);
}
static int state_write(const char *name, const char *version) {
    char d[MAX_PATH], p[MAX_PATH];
    _snprintf(d, MAX_PATH, "%smod_data", g_gamedir);
    CreateDirectoryA(d, NULL);
    setup_data_dir(name, d, MAX_PATH);
    CreateDirectoryA(d, NULL);
    _snprintf(p, MAX_PATH, "%ssetup.state", d);
    FILE *f = fopen(p, "w");
    if (!f) return 0;
    fprintf(f, "version=%s\n", version);
    fclose(f);
    return 1;
}

// The source game the loader's finder picked for a mod this session (mod.setup.source).
static struct { char name[64]; int appid; char dir[MAX_PATH]; } g_src[32];
static int g_nsrc;
static void src_set(const char *name, int appid, const char *dir) {
    int i = 0;
    while (i < g_nsrc && strcmp(g_src[i].name, name)) i++;
    if (i == g_nsrc) { if (g_nsrc >= 32) return; g_nsrc++; }
    _snprintf(g_src[i].name, sizeof g_src[i].name, "%s", name); g_src[i].name[sizeof g_src[i].name - 1] = 0;
    g_src[i].appid = appid;
    _snprintf(g_src[i].dir, MAX_PATH, "%s", dir ? dir : ""); g_src[i].dir[MAX_PATH - 1] = 0;
}

// ── UI: the consent dialog, the progress window ──────────────────────────────────────────────────────────
// The game's window (created before its Direct3DCreate8): owner of our dialogs, so they sit above it and it takes no
// input meanwhile.  A visible top-level window of this thread; none → no owner (top-most still).
static BOOL CALLBACK find_game_wnd(HWND h, LPARAM lp) {
    if (!IsWindowVisible(h) || GetWindow(h, GW_OWNER)) return TRUE;
    *(HWND *)lp = h;
    return FALSE;
}
static HWND game_wnd(void) {
    HWND h = NULL;
    EnumThreadWindows(GetCurrentThreadId(), find_game_wnd, (LPARAM)&h);
    return h;
}
static WCHAR *widen(const char *s) {                       // UTF-8 → UTF-16 (caller frees)
    int n = MultiByteToWideChar(CP_UTF8, 0, s, -1, NULL, 0);
    WCHAR *w = (WCHAR *)malloc(sizeof(WCHAR) * (size_t)(n > 0 ? n : 1));
    if (!w) return NULL;
    if (n > 0) MultiByteToWideChar(CP_UTF8, 0, s, -1, w, n); else w[0] = 0;
    return w;
}
// A controller answers our dialogs too (Steam Deck Game Mode: the pad is no keyboard there): a helper thread polls
// XInput while the box is up; A = Yes / OK, B = No (a button already down when the box opens counts after release).
typedef struct { WORD buttons; BYTE lt, rt; SHORT lx, ly, rx, ry; } pad_t;
typedef struct { DWORD packet; pad_t pad; } padstate_t;
typedef DWORD (WINAPI *PFN_XGet)(DWORD, padstate_t *);
static struct { volatile LONG stop; DWORD tid; const WCHAR *title; UINT kind; } g_pad;
static BOOL CALLBACK find_box(HWND h, LPARAM lp) {
    WCHAR t[200];
    if (GetWindowTextW(h, t, 200) && !wcscmp(t, g_pad.title)) { *(HWND *)lp = h; return FALSE; }
    return TRUE;
}
static DWORD WINAPI pad_thread(LPVOID unused) {
    (void)unused;
    static const char *dlls[] = { "xinput1_4.dll", "xinput1_3.dll", "xinput9_1_0.dll" };
    PFN_XGet get = NULL;
    for (unsigned d = 0; d < sizeof dlls / sizeof *dlls && !get; d++) {
        HMODULE x = LoadLibraryA(dlls[d]);
        if (x) get = (PFN_XGet)(void *)GetProcAddress(x, "XInputGetState");
    }
    if (!get) return 0;
    WORD prev[4] = { 0xffff, 0xffff, 0xffff, 0xffff };   // all "down" at first: a held button needs a release
    DWORD scan = 0;
    while (!g_pad.stop) {
        Sleep(30);
        for (DWORD i = 0; i < 4; i++) {
            if (prev[i] == 0x7777 && GetTickCount() - scan < 2000) continue;   // an empty slot: rescan every 2 s
            padstate_t st;
            if (get(i, &st) != 0) { prev[i] = 0x7777; scan = GetTickCount(); continue; }
            WORD b = st.pad.buttons, down = prev[i] == 0x7777 ? 0 : (WORD)(b & ~prev[i]);
            prev[i] = b;
            int id = down & 0x1000 ? (g_pad.kind == MB_OK ? IDOK : IDYES)        // A
                   : down & 0x2000 ? (g_pad.kind == MB_OK ? IDOK : IDNO) : 0;    // B
            if (!id) continue;
            HWND box = NULL;
            EnumThreadWindows(g_pad.tid, find_box, (LPARAM)&box);
            if (box) {
                ml_log("[setup] pad %lu: %s", (unsigned long)i, id == IDNO ? "B = No" : "A = Yes / OK");
                PostMessageW(box, WM_COMMAND, MAKEWPARAM(id, BN_CLICKED), (LPARAM)GetDlgItem(box, id));
            }
        }
    }
    return 0;
}
static int msgbox(const char *title, const char *text, UINT flags) {
    WCHAR *wt = widen(title), *wx = widen(text);
    g_pad.stop = 0; g_pad.tid = GetCurrentThreadId(); g_pad.title = wt ? wt : L""; g_pad.kind = flags & 0xf;
    HANDLE th = CreateThread(NULL, 0, pad_thread, NULL, 0, NULL);
    int r = MessageBoxW(game_wnd(), wx ? wx : L"", wt ? wt : L"", flags | MB_TOPMOST | MB_SETFOREGROUND);
    g_pad.stop = 1;
    if (th) { WaitForSingleObject(th, 1000); CloseHandle(th); }
    free(wt); free(wx);
    return r;
}

static struct {
    HWND  hwnd;
    char  title[160], text[256];
    double frac;
    DWORD last_pump;
} g_pw;
static LRESULT CALLBACK pw_proc(HWND h, UINT m, WPARAM w, LPARAM l) {
    if (m == WM_PAINT) {
        PAINTSTRUCT ps;
        HDC dc = BeginPaint(h, &ps);
        RECT rc; GetClientRect(h, &rc);
        FillRect(dc, &rc, (HBRUSH)GetStockObject(WHITE_BRUSH));
        HGDIOBJ of = SelectObject(dc, GetStockObject(DEFAULT_GUI_FONT));
        SetBkMode(dc, TRANSPARENT);
        WCHAR *wt = widen(g_pw.title), *wx = widen(g_pw.text);
        RECT r1 = { 16, 14, rc.right - 16, 34 }, r2 = { 16, 78, rc.right - 16, 98 };
        if (wt) DrawTextW(dc, wt, -1, &r1, DT_LEFT | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
        if (wx) DrawTextW(dc, wx, -1, &r2, DT_LEFT | DT_SINGLELINE | DT_PATH_ELLIPSIS | DT_NOPREFIX);
        free(wt); free(wx);
        RECT bar = { 16, 44, rc.right - 16, 66 };
        FrameRect(dc, &bar, (HBRUSH)GetStockObject(GRAY_BRUSH));
        double f = g_pw.frac < 0 ? 0 : g_pw.frac > 1 ? 1 : g_pw.frac;
        RECT fill = { bar.left + 2, bar.top + 2, bar.left + 2 + (int)((bar.right - bar.left - 4) * f), bar.bottom - 2 };
        HBRUSH b = CreateSolidBrush(RGB(0x3a, 0x8e, 0xd6));
        FillRect(dc, &fill, b);
        DeleteObject(b);
        SelectObject(dc, of);
        EndPaint(h, &ps);
        return 0;
    }
    if (m == WM_CLOSE) return 0;                           // no cancel: the step is short, a half-run is just redone
    return DefWindowProcW(h, m, w, l);
}
// Only our window's messages: this is the game's main thread, and its own window must not run (or see a WM_QUIT
// taken from it) in the middle of bring-up.
static void pw_pump(void) {
    MSG msg;
    while (g_pw.hwnd && PeekMessageW(&msg, g_pw.hwnd, 0, 0, PM_REMOVE)) { TranslateMessage(&msg); DispatchMessageW(&msg); }
    g_pw.last_pump = GetTickCount();
}
static void pw_open(const char *title) {
    static int reg;
    if (!reg) {
        WNDCLASSW wc; memset(&wc, 0, sizeof wc);
        wc.lpfnWndProc = pw_proc; wc.hInstance = GetModuleHandleW(NULL); wc.lpszClassName = L"RmlModSetupProgress";
        wc.hCursor = LoadCursorW(NULL, (LPCWSTR)IDC_WAIT);
        RegisterClassW(&wc);
        reg = 1;
    }
    _snprintf(g_pw.title, sizeof g_pw.title, "%s", title); g_pw.title[sizeof g_pw.title - 1] = 0;
    g_pw.text[0] = 0; g_pw.frac = 0;
    int w = 480, h = 150;
    int x = (GetSystemMetrics(SM_CXSCREEN) - w) / 2, y = (GetSystemMetrics(SM_CYSCREEN) - h) / 2;
    g_pw.hwnd = CreateWindowExW(WS_EX_TOPMOST, L"RmlModSetupProgress", L"Recettear Mod Loader \x2014 mod setup",
                                WS_POPUP | WS_CAPTION | WS_VISIBLE, x, y, w, h, game_wnd(), NULL, GetModuleHandleW(NULL), NULL);
    if (g_pw.hwnd) { SetForegroundWindow(g_pw.hwnd); UpdateWindow(g_pw.hwnd); }
    pw_pump();
}
static void pw_set(double frac, const char *text) {
    if (frac >= 0) g_pw.frac = frac;
    if (text) { _snprintf(g_pw.text, sizeof g_pw.text, "%s", text); g_pw.text[sizeof g_pw.text - 1] = 0; }
    if (!g_pw.hwnd) return;
    if (GetTickCount() - g_pw.last_pump < 30 && frac < 1) return;      // repaint at most ~30 times a second
    InvalidateRect(g_pw.hwnd, NULL, FALSE);
    UpdateWindow(g_pw.hwnd);
    pw_pump();
}
static void pw_close(void) {
    if (g_pw.hwnd) { pw_pump(); DestroyWindow(g_pw.hwnd); g_pw.hwnd = NULL; }
}

// ── mod.setup (Lua) ──────────────────────────────────────────────────────────────────────────────────────
static int g_running;   // a setup.lua is executing
int setup_running(void) { return g_running; }
static int l_progress(lua_State *L) {
    double f = lua_isnumber(L, 1) ? lua_tonumber(L, 1) : -1;
    const char *t = lua_isstring(L, 2) ? lua_tostring(L, 2) : NULL;
    pw_set(f, t);
    return 0;
}
void setup_push_lua(lua_State *L, const char *name, const char *dir) {
    char v[64];
    setup_version(dir, v, sizeof v);
    lua_newtable(L);
    lua_pushcfunction(L, l_progress);              lua_setfield(L, -2, "progress");
    lua_pushstring(L, v);                          lua_setfield(L, -2, "version");
    lua_pushboolean(L, setup_is_done(name, dir));  lua_setfield(L, -2, "done");
    lua_pushboolean(L, g_running);                 lua_setfield(L, -2, "running");
    lua_pushboolean(L, has_setup(dir));            lua_setfield(L, -2, "needed");
    for (int i = 0; i < g_nsrc; i++) {
        if (strcmp(g_src[i].name, name)) continue;
        lua_newtable(L);
        if (g_src[i].appid > 0) { lua_pushinteger(L, g_src[i].appid); lua_setfield(L, -2, "appid"); }
        lua_pushstring(L, g_src[i].dir);           lua_setfield(L, -2, "dir");
        lua_setfield(L, -2, "source");
        break;
    }
}

// ── the per-mod step ─────────────────────────────────────────────────────────────────────────────────────
static int trusted(const char *name) {                     // rml_loader.cfg setup_trust = a,b | *  (automation)
    const char *t = config_get_str("setup_trust", NULL);
    if (!t) return 0;
    size_t n = strlen(name);
    for (const char *p = t; *p; ) {
        while (*p == ',' || *p == ' ') p++;
        const char *e = p;
        while (*e && *e != ',' && *e != ' ') e++;
        if ((size_t)(e - p) == 1 && *p == '*') return 1;
        if ((size_t)(e - p) == n && strncmp(p, name, n) == 0) return 1;
        p = e;
    }
    return 0;
}

// [setup] needs_steam_app = APPID | [APPID, …] (+ needs_dir / needs_marker: a value for all, or a parallel list):
// the data source is another Steam game.  The loader's own finder (core/lua/fs.lua steam.app; no mod code runs) tries
// each app in order, the first found wins (→ mod.setup.source).  None found and the mod's needs_config key unset →
// 0: the mod stays off quietly (no dialog, no error box each start; checked again every start).  1 = go on.
static int source_ok(const char *name, const char *tp) {
    char raw[512], ncfg[64] = "";
    char apps[LIST_MAX][160], dirs[LIST_MAX][160], marks[LIST_MAX][160];
    if (!toml_get(tp, "setup", "needs_steam_app", raw, sizeof raw)) return 1;
    int na = toml_list(raw, apps);
    int nd = toml_get(tp, "setup", "needs_dir", raw, sizeof raw) ? toml_list(raw, dirs) : 0;
    int nm = toml_get(tp, "setup", "needs_marker", raw, sizeof raw) ? toml_list(raw, marks) : 0;
    if (toml_get(tp, "setup", "needs_config", ncfg, sizeof ncfg) && ncfg[0]) {
        char key[160]; _snprintf(key, sizeof key, "%s.%s", name, ncfg); key[sizeof key - 1] = 0;
        const char *ov = config_mod_get(key);
        if (ov && *ov) { src_set(name, 0, ov); ml_log("[setup] %s: source folder from %s = %s", name, key, ov); return 1; }
    }
    char why[200] = "", list[200] = "";
    int unknown = 0, any = 0;
    for (int i = 0; i < na; i++) {
        int app = atoi(apps[i]);
        if (app <= 0) continue;
        any = 1;
        const char *d = i < nd ? dirs[i] : nd == 1 ? dirs[0] : "";
        const char *m = i < nm ? marks[i] : nm == 1 ? marks[0] : "";
        char found[MAX_PATH] = "", w[200] = "";
        int f = lh_steam_app_found(app, d, m, found, sizeof found, w, sizeof w);
        size_t L = strlen(list);
        _snprintf(list + L, sizeof list - L, "%s%d (%s)", L ? ", " : "", app, d[0] ? d : "?"); list[sizeof list - 1] = 0;
        if (f == 1) {
            src_set(name, app, found);
            ml_log("[setup] %s: source = Steam app %d at %s", name, app, found);
            return 1;
        }
        if (f < 0) unknown = 1;
        if (w[0]) { _snprintf(why, sizeof why, "%s", w); why[sizeof why - 1] = 0; }
    }
    if (!any) return 1;
    if (unknown) { ml_log("[setup] %s: could not check for Steam app(s) %s (%s) — asking as usual", name, list, why); return 1; }
    ml_log("[setup] %s: needs Steam app %s — not found (%s): the mod stays off, no dialog", name, list, why);
    return 0;
}

int setup_mod(const char *name, const char *dir) {
    if (!has_setup(dir)) return 1;
    char ver[64], tp[MAX_PATH], sp[MAX_PATH];
    setup_version(dir, ver, sizeof ver);
    _snprintf(tp, MAX_PATH, "%s\\mod.toml", dir);
    _snprintf(sp, MAX_PATH, "%s\\setup.lua", dir);
    if (state_matches(name, ver)) {
        char raw[16];
        // done: still name the source for mod.setup.source (the mod's init may read from it); never blocks the mod
        if (toml_get(tp, "setup", "needs_steam_app", raw, sizeof raw)) source_ok(name, tp);
        return 1;
    }

    char title[128], mver[64], authors[256], summary[900];
    if (!toml_get(tp, "mod", "name", title, sizeof title) || !title[0]) _snprintf(title, sizeof title, "%s", name);
    toml_get(tp, "mod", "version", mver, sizeof mver);
    toml_get(tp, "mod", "authors", authors, sizeof authors);
    {   // ["a", "b"] → a, b
        char *w = authors;
        for (char *r = authors; *r; r++) if (*r != '[' && *r != ']' && *r != '"') *w++ = *r;
        *w = 0;
    }
    if (!toml_get(tp, "setup", "summary", summary, sizeof summary) || !summary[0])
        _snprintf(summary, sizeof summary, "(the mod does not say)");

    if (!source_ok(name, tp)) return 0;

    int silent = trusted(name);
    if (!silent) {
        char text[2400];
        _snprintf(text, sizeof text,
            "The mod \"%s\" needs to run a one-time setup step before it can be used.\n\n"
            "Mod: %s %s%s%s\n"
            "Folder: %s\n\n"
            "What the mod says its setup does:\n%s\n\n"
            "SECURITY WARNING\n"
            "Mods are programs. This setup, and the mod itself, run with the same access to your files and your "
            "computer as the game. The mod loader cannot check what a mod really does. Continue only if you trust "
            "this mod and the place you got it from.\n\n"
            "Run the setup now?\n\n"
            "Yes: run the setup, then start the game with this mod.\n"
            "No: start the game without this mod (you will be asked again next time).\n\n"
            "On a controller: A = Yes, B = No.",
            title, name, mver, authors[0] ? "  by " : "", authors, dir, summary);
        text[sizeof text - 1] = 0;
        ml_log("[setup] %s: asking for consent (setup version %s)", name, ver);
        int r = msgbox("Recettear Mod Loader \xe2\x80\x94 first-time mod setup", text, MB_YESNO | MB_ICONWARNING | MB_DEFBUTTON2);
        if (r != IDYES) { ml_log("[setup] %s: declined — the mod is skipped this session", name); return 0; }
        ml_log("[setup] %s: consent given", name);
    } else {
        ml_log("[setup] %s: pre-approved by rml_loader.cfg setup_trust (no dialog)", name);
    }

    char pt[200], err[700] = "";
    _snprintf(pt, sizeof pt, "Setting up \"%s\" (one time only)\xe2\x80\xa6", title);
    pw_open(pt);
    g_running = 1;
    DWORD t0 = GetTickCount();
    int ok = lh_run_setup(name, dir, sp, err, sizeof err);
    g_running = 0;
    pw_close();
    if (!ok) {
        ml_log("[setup] %s: FAILED after %lu ms: %s", name, (unsigned long)(GetTickCount() - t0), err);
        if (!silent) {
            char text[1400];
            _snprintf(text, sizeof text,
                "The setup of \"%s\" did not finish:\n\n%s\n\n"
                "The game will start without this mod. The setup is offered again next time.\n"
                "(Details: rml.log beside the game.)", title, err);
            text[sizeof text - 1] = 0;
            msgbox("Recettear Mod Loader \xe2\x80\x94 mod setup failed", text, MB_OK | MB_ICONERROR);
        }
        return 0;
    }
    if (!state_write(name, ver)) ml_log("[setup] %s: could not record the setup state (it will run again next time)", name);
    ml_log("[setup] %s: done in %lu ms (setup version %s)", name, (unsigned long)(GetTickCount() - t0), ver);
    return 1;
}
