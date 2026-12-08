// core/lua_host.c — LuaJIT runtime backing the mod.* API (P0 surface).
//
// One shared lua_State, JIT forced off (interpreter + FFI only — the stable mode
// for an injected DLL: no JIT code pages in the game's address space; FFI stays on
// for later native calls / struct cdefs).  Each Lua mod runs inside its own
// environment table + a protected call, so a faulting mod is caught + logged and
// never takes down the game or the other mods (loader invariant #7).
//
// P0 `mod` table:  mod.name  mod.dir  mod.log(...)  mod.loader  mod.loader_version
// Later phases add mod.mem / mod.hook / mod.main / mod.on_frame / mod.ui onto the
// same table (docs/DESIGN.md).  P0 runs init.lua on the loader thread; the
// main-thread executor (P2) will marshal engine-touching work onto the game thread.

#include "loader_internal.h"
#include "lua_host.h"
#include "ui_imgui.h"
#include "mem.h"
#include "game_bindings.h"
void recet_bindings_register(void);
#include "executor.h"
#include "hooks.h"
#include "config.h"
#include "label.h"
#include "edition.h"
#include "d3d8_wrap.h"
#include "gfx.h"
#include "interp.h"
#include "pace.h"
#include "d3d9_shim.h"
#include "wide.h"
#include "widebg.h"
#include "proc.h"
#include "input.h"
#include "lockstep.h"
#include "sym.h"
#include "assets.h"
#include "setup.h"

#include <string.h>
#include <stdlib.h>
#include <math.h>
#include <stdio.h>

#include "lua.h"
#include "lualib.h"
#include "lauxlib.h"
#include "luajit.h"

// The shared Lua state.  Touched ONLY on the engine thread: mod init + on_frame + hook
// dispatch (executor safepoint) and the per-frame UI snapshot build (ui_build, also on the
// safepoint) all run there.  The UI thread never touches it — it consumes a lock-free snapshot
// (none yet), so there is no cross-thread lua_State access and no lock (P5, decoupled model).
static lua_State *g_L;

// mod.config factory + mod.toml [loader]-meta reader (embedded Lua closures, built once at lh_init):
// make_mod_config(modid, toml) -> a per-mod config table; read_meta(toml) -> { api=, min_version= }
// for the API-compat load gate.  See CONFIG_LUA below.  LUA_NOREF until built.
static int g_mkconfig_ref = LUA_NOREF;
static int g_meta_ref     = LUA_NOREF;

// mod.log(...) — like print(): tostring() each arg, space-join, route to the loader
// log with the mod's name (carried as an upvalue so every mod's log is attributed).
static int l_mod_log(lua_State *L) {
    const char *name = lua_tostring(L, lua_upvalueindex(1));
    int n = lua_gettop(L);
    char buf[1024];
    size_t off = 0;
    for (int i = 1; i <= n; i++) {
        lua_getglobal(L, "tostring");
        lua_pushvalue(L, i);
        lua_call(L, 1, 1);
        const char *s = lua_tostring(L, -1);
        if (!s) s = "?";
        off += (size_t)_snprintf(buf + off, sizeof buf - off, "%s%s", (i > 1 ? " " : ""), s);
        lua_pop(L, 1);
        if (off >= sizeof buf - 1) break;
    }
    buf[sizeof buf - 1] = 0;
    ml_log("[mod] %s: %s", name ? name : "?", buf);
    return 0;
}

static int l_frame(lua_State *L) { lua_pushnumber(L, exec_frame()); return 1; }
static int l_tick(lua_State *L)  { lua_pushnumber(L, exec_tick()); return 1; }
static int l_presents(lua_State *L) { lua_pushnumber(L, d3dw_presents()); return 1; }
// mod.screen.shot(path [, "output"|"game"]) — the NEXT Present as a 24-bit BMP (engine thread only): the output
// (default; what the user sees) or the game buffer (render-scale resolution).
// Returns true if queued; the file exists once mod.screen.presents() has advanced.
static int l_shot(lua_State *L) {
    if (GetCurrentThreadId() != exec_main_tid()) { lua_pushnil(L); lua_pushstring(L, "not on the engine thread"); return 2; }
    const char *which = luaL_optstring(L, 2, "output");
    int ok = d3dw_request_shot(luaL_checkstring(L, 1), !strcmp(which, "game"));
    lua_pushboolean(L, ok);
    if (!ok) { lua_pushstring(L, d3dw_shot_pending() ? "a shot is already pending" : "no device yet"); return 2; }
    return 1;
}

// mod.screen.info() — the graphics layer's resolved settings (gfx.h).
static int l_gfx(lua_State *L) {
    static const char *const DISP[] = { "retail", "windowed", "borderless", "exclusive" };
    lua_newtable(L);
#define F(k, v) (lua_pushinteger(L, (v)), lua_setfield(L, -2, k))
    F("backend", g_gfx.backend); F("out_w", g_gfx.out_w); F("out_h", g_gfx.out_h); F("base_w", g_gfx.base_w);
    F("base_h", g_gfx.base_h); F("off_x", g_gfx.off_x); F("off_y", g_gfx.off_y); F("scale", g_gfx.scale);
    F("game_w", g_gfx.game_w); F("game_h", g_gfx.game_h); F("vsync", g_gfx.vsync); F("refresh", g_gfx.refresh);
    F("depth24", g_gfx.depth24); F("view_w", g_gfx.view_w); F("overlay", g_gfx.overlay); F("retail_w", g_gfx.retail_w); F("retail_h", g_gfx.retail_h);
#undef F
    lua_pushstring(L, DISP[g_gfx.display & 3]); lua_setfield(L, -2, "display");
    lua_pushnumber(L, g_gfx.aspect); lua_setfield(L, -2, "aspect");
    lua_pushboolean(L, wide_active()); lua_setfield(L, -2, "wide");
    return 1;
}

// mod.gfx.apply{display=, width=, height=, scale=, aspect=, vsync=, refresh=, fullbg=, hud=} — live graphics settings.
// fullbg / hud apply at once; the rest go through retail's Reset path (d3d9; on the next frames).  Returns
// ok, "live" | "reset" | err.  Strings as in rml_loader.cfg (core/gfx.h); width = height = 0 = the mode's default.
static int l_gfx_apply(lua_State *L) {
    luaL_checktype(L, 1, LUA_TTABLE);
    GfxReq q = { -1, -1, -1, -1, -2, -1, 0, 0 };
    int need_reset = 0;
    lua_getfield(L, 1, "display");
    if (lua_isstring(L, -1)) { q.display = gfx_parse_display(lua_tostring(L, -1)); need_reset = 1; }
    lua_pop(L, 1);
    lua_getfield(L, 1, "width"); lua_getfield(L, 1, "height");
    if (lua_isnumber(L, -2) && lua_isnumber(L, -1)) { q.w = (int)lua_tointeger(L, -2); q.h = (int)lua_tointeger(L, -1); need_reset = 1; }
    lua_pop(L, 2);
    lua_getfield(L, 1, "scale");
    if (lua_isnumber(L, -1)) { q.scale = (int)lua_tointeger(L, -1); need_reset = 1; }
    lua_pop(L, 1);
    lua_getfield(L, 1, "aspect");
    if (lua_isstring(L, -1)) { q.set_aspect = 1; q.aspect = gfx_parse_aspect(lua_tostring(L, -1)); need_reset = 1; }
    lua_pop(L, 1);
    lua_getfield(L, 1, "vsync");
    if (lua_isboolean(L, -1)) { q.vsync = lua_toboolean(L, -1); need_reset = 1; }
    else if (lua_isstring(L, -1)) { q.vsync = gfx_parse_vsync(lua_tostring(L, -1)); need_reset = 1; }
    lua_pop(L, 1);
    lua_getfield(L, 1, "refresh");
    if (lua_isnumber(L, -1)) { q.refresh = (int)lua_tointeger(L, -1); need_reset = 1; }
    lua_pop(L, 1);
    int fb = -1, hud = -1;
    lua_getfield(L, 1, "fullbg");
    if (lua_isstring(L, -1)) fb = wide_parse_fullbg(lua_tostring(L, -1));
    lua_pop(L, 1);
    lua_getfield(L, 1, "hud");
    if (lua_isnumber(L, -1)) hud = (int)lua_tointeger(L, -1);
    lua_pop(L, 1);
    if (fb >= 0 || hud >= 0) wide_set_opts(fb, hud, -1);
    if (need_reset && !gfx_request(&q)) { lua_pushnil(L); lua_pushstring(L, "needs backend=d3d9 (restart to apply)"); return 2; }
    lua_pushboolean(L, 1); lua_pushstring(L, need_reset ? "reset" : "live");
    return 2;
}
// mod.assets.slot(path) for ui.lua (the mod.assets table itself: core/assets.c)
static int l_asset_slot(lua_State *L) {
    int *s = assets_slot(luaL_checkstring(L, 1));
    if (s) lua_pushnumber(L, (lua_Number)(uintptr_t)s); else lua_pushnil(L);
    return 1;
}
// label(text, {face, px, weight, italic, top, bottom, edge_rgb, edge, shadow}) → slot (number), w, h — core/label.c
static int l_label(lua_State *L) {
    const char *text = luaL_checkstring(L, 1);
    label_style st; memset(&st, 0, sizeof st);
    st.px = 24; st.top = 0xffffff; st.bottom = 0xffffff; st.edge = 2; st.shadow = 2;
    if (lua_istable(L, 2)) {
#define OPTI(f, n) lua_getfield(L, 2, n); if (lua_isnumber(L, -1)) st.f = (__typeof__(st.f))lua_tonumber(L, -1); lua_pop(L, 1)
        OPTI(px, "px"); OPTI(weight, "weight"); OPTI(top, "top"); OPTI(bottom, "bottom"); OPTI(edge_rgb, "edge_rgb");
        OPTI(edge, "edge"); OPTI(shadow, "shadow"); OPTI(fat, "fat");
#undef OPTI
        lua_getfield(L, 2, "italic"); st.italic = lua_toboolean(L, -1); lua_pop(L, 1);
        lua_getfield(L, 2, "face");
        if (lua_isstring(L, -1)) _snprintf(st.face, sizeof st.face - 1, "%s", lua_tostring(L, -1));
        lua_pop(L, 1);
    }
    int *slot = (int *)calloc(4, sizeof(int));
    void *dev = *(void **)0x73dfcbc;                      // retail's device pointer (our wrapper)
    if (!slot || !label_make(dev, &st, text, slot)) { free(slot); lua_pushnil(L); return 1; }
    lua_pushnumber(L, (lua_Number)(uintptr_t)slot); lua_pushinteger(L, slot[1]); lua_pushinteger(L, slot[2]);
    return 3;
}
// mod.ui.native — core/lua/ui.lua, built once (shared by every mod: one page registry, one set of hooks)
extern const char rml_lua_ui[];
static int l_anchor(lua_State *L);
static int g_ui_ref = LUA_NOREF;
static int l_ui_log(lua_State *L) { ml_log("%s", luaL_checkstring(L, 1)); return 0; }
// The title screen's corner line ("Recettear Mod Loader 0.7.0" + "N mods"), or nothing: rml_loader.cfg watermark = 0.
static int g_mods_ok;
static int l_watermark(lua_State *L) {
    if (!config_get_bool("watermark", 1)) return 0;
    lua_pushstring(L, RML_ML_NAME " " RML_ML_VERSION);
    if (g_mods_ok == 1) lua_pushstring(L, "1 mod loaded");
    else lua_pushfstring(L, "%d mods loaded", g_mods_ok);
    return 2;
}
static void push_ui(lua_State *L) {
    if (g_ui_ref == LUA_NOREF) {
        if (luaL_loadbuffer(L, rml_lua_ui, strlen(rml_lua_ui), "=ui.lua") != 0) {
            ml_log("[ui] ui.lua failed to load: %s", lua_tostring(L, -1)); lua_pop(L, 1); lua_pushnil(L); return;
        }
        mem_push_lua(L); sym_push_lua(L); hooks_push_table(L);
        lua_pushcfunction(L, l_ui_log);
        lua_newtable(L);
        lua_pushcfunction(L, l_asset_slot); lua_setfield(L, -2, "slot");
        lua_pushcfunction(L, l_label); lua_setfield(L, -2, "label");
        lua_pushcfunction(L, l_anchor); lua_setfield(L, -2, "anchor");
        lua_pushcfunction(L, l_watermark); lua_setfield(L, -2, "watermark");
        lua_pushcfunction(L, l_frame);
        if (lua_pcall(L, 6, 1, 0) != 0) { ml_log("[ui] ui.lua failed: %s", lua_tostring(L, -1)); lua_pop(L, 1); lua_pushnil(L); return; }
        g_ui_ref = luaL_ref(L, LUA_REGISTRYINDEX);
    }
    lua_rawgeti(L, LUA_REGISTRYINDEX, g_ui_ref);
}
extern const char rml_lua_store[];
// mod.store — core/lua/store.lua, built once (one live table per mod, one set of hooks); each mod gets its view
static int g_store_ref = LUA_NOREF;
static int l_mkdir(lua_State *L) { lua_pushboolean(L, CreateDirectoryA(luaL_checkstring(L, 1), NULL) != 0); return 1; }
// the shared module table (built + hooks installed on first use); also handed to mod.game.save (its run identity)
void store_push_module(lua_State *L) {
    if (g_store_ref == LUA_NOREF) {
        if (luaL_loadbuffer(L, rml_lua_store, strlen(rml_lua_store), "=store.lua") != 0) {
            ml_log("[store] store.lua failed to load: %s", lua_tostring(L, -1)); lua_pop(L, 1); lua_pushnil(L); return;
        }
        mem_push_lua(L); hooks_push_table(L);
        lua_pushcfunction(L, l_ui_log);
        lua_pushstring(L, g_gamedir);
        lua_pushcfunction(L, l_mkdir);
        exec_push_on_ev(L, EXEC_EV_TICK);
        if (lua_pcall(L, 6, 1, 0) != 0) { ml_log("[store] store.lua failed: %s", lua_tostring(L, -1)); lua_pop(L, 1); lua_pushnil(L); return; }
        lua_getfield(L, -1, "install");
        if (lua_pcall(L, 0, 0, 0) != 0) { ml_log("[store] install failed: %s", lua_tostring(L, -1)); lua_pop(L, 1); }
        g_store_ref = luaL_ref(L, LUA_REGISTRYINDEX);
    }
    lua_rawgeti(L, LUA_REGISTRYINDEX, g_store_ref);
}
// built at the first safepoint even with no mod installed: mod.game.save's run identity needs every load / save seen
void lh_core_services(void) {
    if (!g_L) return;
    store_push_module(g_L); lua_pop(g_L, 1);
    // the UI kit too, mods or not: it draws the loader's line on the title screen (not in lockstep runs: a pinned run
    // without mods stays free of our render hooks)
    if (!ls_active() && edition_known() && config_get_bool("watermark", 1)) { push_ui(g_L); lua_pop(g_L, 1); }
}
static void push_store_view(lua_State *L, const char *id) {
    store_push_module(L);
    if (lua_isnil(L, -1)) return;
    lua_getfield(L, -1, "view");
    lua_pushstring(L, id);
    if (lua_pcall(L, 1, 1, 0) != 0) { ml_log("[store] view failed: %s", lua_tostring(L, -1)); lua_pop(L, 1); lua_pushnil(L); }
    lua_remove(L, -2);
}
// mod.gfx.modes() — the adapter's display modes {w, h, hz} (32-bit, distinct, sorted); mod.gfx.monitor() — the game
// window's monitor {w, h, hz} (the desktop mode); mod.gfx.wanted() — what was asked {display, width, height, aspect, fullbg, hud}
static int l_gfx_modes(lua_State *L) {
    lua_newtable(L);
    DEVMODEA dm; int n = 0, seen[256][3], ns = 0;
    for (DWORD i = 0; ; i++) {
        memset(&dm, 0, sizeof dm); dm.dmSize = sizeof dm;
        if (!EnumDisplaySettingsA(NULL, i, &dm)) break;
        if (dm.dmBitsPerPel != 32) continue;
        int dup = 0;
        for (int k = 0; k < ns; k++)
            if (seen[k][0] == (int)dm.dmPelsWidth && seen[k][1] == (int)dm.dmPelsHeight && seen[k][2] == (int)dm.dmDisplayFrequency) dup = 1;
        if (dup || ns >= 256) continue;
        seen[ns][0] = (int)dm.dmPelsWidth; seen[ns][1] = (int)dm.dmPelsHeight; seen[ns][2] = (int)dm.dmDisplayFrequency; ns++;
        lua_newtable(L);
        lua_pushinteger(L, dm.dmPelsWidth); lua_setfield(L, -2, "w");
        lua_pushinteger(L, dm.dmPelsHeight); lua_setfield(L, -2, "h");
        lua_pushinteger(L, dm.dmDisplayFrequency); lua_setfield(L, -2, "hz");
        lua_rawseti(L, -2, ++n);
    }
    return 1;
}
static int l_gfx_monitor(lua_State *L) {
    HWND h = (HWND)(uintptr_t)*(volatile uint32_t *)0x73dfc7cu;
    MONITORINFOEXA mi; memset(&mi, 0, sizeof mi); mi.cbSize = sizeof mi;
    HMONITOR m = MonitorFromWindow(h, MONITOR_DEFAULTTOPRIMARY);
    DEVMODEA dm; memset(&dm, 0, sizeof dm); dm.dmSize = sizeof dm;
    lua_newtable(L);
    if (m && GetMonitorInfoA(m, (MONITORINFO *)&mi)) {
        lua_pushinteger(L, mi.rcMonitor.right - mi.rcMonitor.left); lua_setfield(L, -2, "w");
        lua_pushinteger(L, mi.rcMonitor.bottom - mi.rcMonitor.top); lua_setfield(L, -2, "h");
        if (EnumDisplaySettingsA(mi.szDevice, ENUM_CURRENT_SETTINGS, &dm)) { lua_pushinteger(L, dm.dmDisplayFrequency); lua_setfield(L, -2, "hz"); }
    }
    return 1;
}
static int l_gfx_wanted(lua_State *L) {
    static const char *const DISP[] = { "retail", "windowed", "borderless", "exclusive" };
    static const char *const BG[] = { "auto", "pillar", "cover", "stretch" };
    int w, h; gfx_want_size(&w, &h);
    lua_newtable(L);
    lua_pushstring(L, DISP[gfx_want_display() & 3]); lua_setfield(L, -2, "display");
    lua_pushinteger(L, w); lua_setfield(L, -2, "width");
    lua_pushinteger(L, h); lua_setfield(L, -2, "height");
    float a = gfx_want_aspect();
    char buf[32];
    if (a == 0) strcpy(buf, "4:3"); else if (a < 0) strcpy(buf, "fill"); else _snprintf(buf, sizeof buf, "%.4f", (double)a);
    lua_pushstring(L, buf); lua_setfield(L, -2, "aspect");
    lua_pushstring(L, BG[wide_fullbg() & 3]); lua_setfield(L, -2, "fullbg");
    lua_pushinteger(L, wide_hud()); lua_setfield(L, -2, "hud");
    lua_pushboolean(L, gfx_pending()); lua_setfield(L, -2, "pending");
    return 1;
}

// mod.screen.draws([filter [, raw]]) — widescreen: last frame's 2D quads {path, kind, act, x0, y0, x1, y1} (virtual 640×480).
// Consecutive quads with the same texture + action are merged into one entry (bbox, n) unless `raw`.  filter: path
// substring.
static int l_draws(lua_State *L) {
    const wide_draw_t *d; int n = wide_draws(&d);
    const char *flt = luaL_optstring(L, 1, NULL);
    int raw = lua_toboolean(L, 2);   // one entry per quad (no merging)
    static const char *const KIND[] = { "none", "rt", "fill", "image" };
    lua_newtable(L);
    int k = 0;
    for (int i = 0; i < n; ) {
        int j = i + 1;
        float x0 = d[i].x0, y0 = d[i].y0, x1 = d[i].x1, y1 = d[i].y1;
        while (!raw && j < n && d[j].tex == d[i].tex && d[j].act == d[i].act) {
            if (d[j].x0 < x0) x0 = d[j].x0;
            if (d[j].y0 < y0) y0 = d[j].y0;
            if (d[j].x1 > x1) x1 = d[j].x1;
            if (d[j].y1 > y1) y1 = d[j].y1;
            j++;
        }
        if (!flt || (d[i].path && strstr(d[i].path, flt))) {
            lua_newtable(L);
            lua_pushstring(L, d[i].path ? d[i].path : ""); lua_setfield(L, -2, "path");
            lua_pushstring(L, KIND[d[i].kind & 3]); lua_setfield(L, -2, "kind");
            char a[2] = { d[i].act, 0 }; lua_pushstring(L, a); lua_setfield(L, -2, "act");
            lua_pushinteger(L, j - i); lua_setfield(L, -2, "n");
            lua_pushnumber(L, floorf(x0 * 10) / 10); lua_setfield(L, -2, "x0");
            lua_pushnumber(L, floorf(y0 * 10) / 10); lua_setfield(L, -2, "y0");
            lua_pushnumber(L, ceilf(x1 * 10) / 10); lua_setfield(L, -2, "x1");
            lua_pushnumber(L, ceilf(y1 * 10) / 10); lua_setfield(L, -2, "y1");
            lua_rawseti(L, -2, ++k);
        }
        i = j;
    }
    return 1;
}
static int l_reload_hud(lua_State *L) { wide_reload_rules(); lua_pushboolean(L, wide_active()); return 1; }

// mod.screen.anchor(side) — "L" / "R" / "C": the mod's own 2D draws from now on are anchored like a HUD piece of that
// side in widescreen (pushed to the screen edge by hud= %); nil = retail's table decides again.  Always reset it.
static int l_anchor(lua_State *L) {
    const char *s = lua_isstring(L, 1) ? lua_tostring(L, 1) : "";
    wide_force(s[0] ? (char)(s[0] & ~0x20) : 0);
    return 0;
}

// mod.screen.lose_device() — test hook (d3d9 backend): the device reports lost until the game's own Reset runs.
// mod.screen.resets() — Reset calls the shim has seen.
static int l_lose(lua_State *L)   { if (!shim9_active()) { lua_pushnil(L); lua_pushstring(L, "backend d3d9 only"); return 2; }
                                    shim9_fake_lost(); lua_pushboolean(L, 1); return 1; }
static int l_resets(lua_State *L) { lua_pushinteger(L, (lua_Integer)shim9_resets()); return 1; }

// Pure-Lua shared modules (API 1.20, from sotes): core/lua/fs.lua → mod.fs + mod.steam, core/lua/image.lua → mod.image.
// Each chunk is called once with (log) and returns {name = module}; every mod's `mod` table gets the same modules.
extern const char rml_lua_fs[], rml_lua_image[];
static struct { char name[16]; int ref; } g_lib[8];
static int g_nlib;
static void lib_lua_init(lua_State *L, const char *what, const char *src) {
    if (luaL_loadbuffer(L, src, strlen(src), what) != 0) { ml_log("[lua] %s: %s", what, lua_tostring(L, -1)); lua_pop(L, 1); return; }
    lua_pushcfunction(L, l_ui_log);
    if (lua_pcall(L, 1, 1, 0) != 0) { ml_log("[lua] %s: %s", what, lua_tostring(L, -1)); lua_pop(L, 1); return; }
    if (lua_istable(L, -1)) {
        lua_pushnil(L);
        while (lua_next(L, -2)) {
            if (lua_type(L, -2) == LUA_TSTRING && g_nlib < 8) {
                _snprintf(g_lib[g_nlib].name, sizeof g_lib[0].name, "%s", lua_tostring(L, -2));
                g_lib[g_nlib++].ref = luaL_ref(L, LUA_REGISTRYINDEX);   // pops the value
            } else lua_pop(L, 1);
        }
    }
    lua_pop(L, 1);
}

// Build + push a fresh per-mod `mod` table (its own name/dir/log closure).
static void push_mod_table(lua_State *L, const char *name, const char *dir) {
    lua_newtable(L);

    lua_pushstring(L, name);                 lua_setfield(L, -2, "name");
    {   // with a trailing separator, as MOD-FORMAT documents (mod.dir .. "file")
        size_t n = strlen(dir);
        lua_pushstring(L, dir);
        if (n && dir[n - 1] != '\\' && dir[n - 1] != '/') { lua_pushstring(L, "\\"); lua_concat(L, 2); }
        lua_setfield(L, -2, "dir");
    }
    lua_pushstring(L, RML_ML_NAME);          lua_setfield(L, -2, "loader");
    lua_pushstring(L, RML_ML_VERSION);       lua_setfield(L, -2, "loader_version");
    lua_pushstring(L, RML_API_VERSION);      lua_setfield(L, -2, "api_version");   // the mod API contract (MAJ.MIN)

    lua_pushstring(L, name);                 // upvalue for the log closure
    lua_pushcclosure(L, l_mod_log, 1);       lua_setfield(L, -2, "log");

    mem_push_lua(L);                         lua_setfield(L, -2, "mem");      // guarded memory
    gb_push_lua(L);                          lua_setfield(L, -2, "game");     // game bindings (S2+)
    exec_push_main(L);                       lua_setfield(L, -2, "main");     // run on the main thread
    exec_push_on_frame(L);                   lua_setfield(L, -2, "on_frame"); // per rendered frame (render entry)
    exec_push_on_render(L);                  lua_setfield(L, -2, "on_render");// (pre, post) around render
    exec_push_on_ev(L, EXEC_EV_TICK);        lua_setfield(L, -2, "on_tick");  // after each sim_a (game tick)
    exec_push_on_ev(L, EXEC_EV_PRESENT);     lua_setfield(L, -2, "on_present");// before each Present
    hooks_push_table(L);                     lua_setfield(L, -2, "hook");     // chained hook registry
    lua_pushstring(L, edition_tag());        lua_setfield(L, -2, "edition");  // "en-1.108" / "unknown"
    lua_pushstring(L, edition_packaging());  lua_setfield(L, -2, "packaging");// "steam" / "unpacked"
    lua_pushcfunction(L, l_frame);           lua_setfield(L, -2, "frame");    // rendered frames since armed
    lua_pushcfunction(L, l_tick);            lua_setfield(L, -2, "tick");     // game ticks since armed
    input_push_lua(L);                       lua_setfield(L, -2, "input");
    sym_push_lua(L);                         lua_setfield(L, -2, "sym");      // named retail symbols    // keys / mouse / pad filter
    proc_push_lua(L);                        lua_setfield(L, -2, "proc");     // helper programs (S9)
    ls_install_lua(L, lua_gettop(L));                                         // mod.lockstep
    lua_newtable(L);
    lua_pushcfunction(L, l_shot);            lua_setfield(L, -2, "shot");
    lua_pushcfunction(L, l_presents);        lua_setfield(L, -2, "presents");
    lua_pushcfunction(L, l_gfx);             lua_setfield(L, -2, "info");
    lua_pushcfunction(L, l_lose);            lua_setfield(L, -2, "lose_device");
    lua_pushcfunction(L, l_resets);          lua_setfield(L, -2, "resets");
    lua_pushcfunction(L, l_draws);           lua_setfield(L, -2, "draws");
    lua_pushcfunction(L, l_reload_hud);      lua_setfield(L, -2, "reload_hud");
    lua_pushcfunction(L, l_anchor);          lua_setfield(L, -2, "anchor");
    widebg_push_lua(L);                                                       // widen / widened (S9)
    lua_setfield(L, -2, "screen");
    lua_newtable(L);                                                          // mod.gfx (S5): live settings
    lua_pushcfunction(L, l_gfx_apply);       lua_setfield(L, -2, "apply");
    lua_pushcfunction(L, l_gfx_modes);       lua_setfield(L, -2, "modes");
    lua_pushcfunction(L, l_gfx_monitor);     lua_setfield(L, -2, "monitor");
    lua_pushcfunction(L, l_gfx_wanted);      lua_setfield(L, -2, "wanted");
    interp_push_lua(L);                                                       // interp / interp_set / interp_replay (S10)
    pace_push_lua(L);                                                         // pace / pace_set (handheld pacing, core/pace.h)
    lua_setfield(L, -2, "gfx");
    assets_push_lua(L);                      lua_setfield(L, -2, "assets");  // mod.assets (core/assets.h)
    lua_newtable(L);                                                          // mod.ui (S5): .native = the shared kit
    push_ui(L);                              lua_setfield(L, -2, "native");
    ui_imgui_push(L);                                                         // panel / window / widgets (S11, dev overlay)
    lua_setfield(L, -2, "ui");

    // mod.config — the mod's own settings, schema from <dir>\mod.toml [config], values namespaced in
    // rml_mods.cfg.  Built by the embedded factory (CONFIG_LUA).  get/set/schema; nil if the factory
    // failed to build (a mod with no mod.toml still gets a working config with an empty schema).
    // mod.store (API 1.12) — per-save data beside save.dat, following retail's save / load calls (core/lua/store.lua)
    {   // mod.data_dir: <game>\mod_data\<name>\ — the mod's own writable folder (setup output, caches); mod.setup (1.20)
        char dd[MAX_PATH];
        setup_data_dir(name, dd, MAX_PATH);
        lua_pushstring(L, dd);               lua_setfield(L, -2, "data_dir");
        setup_push_lua(L, name, dir);        lua_setfield(L, -2, "setup");
    }
    { void media_push_lua(lua_State *); media_push_lua(L); lua_setfield(L, -2, "media"); }   // mod.media (1.20)
    for (int i = 0; i < g_nlib; i++) {       // the pure-Lua shared modules: mod.fs / mod.steam / mod.image (1.20)
        lua_rawgeti(L, LUA_REGISTRYINDEX, g_lib[i].ref);
        lua_setfield(L, -2, g_lib[i].name);
    }
    // a setup.lua runs inside bring-up, before the code-hash check: building mod.store would arm its hooks there
    if (!setup_running()) { push_store_view(L, name); lua_setfield(L, -2, "store"); }
    if (g_mkconfig_ref != LUA_NOREF) {
        char tp[MAX_PATH];
        _snprintf(tp, MAX_PATH, "%s\\mod.toml", dir);
        lua_rawgeti(L, LUA_REGISTRYINDEX, g_mkconfig_ref);   // make_mod_config(id, toml, ui, store)
        lua_pushstring(L, name);
        lua_pushstring(L, tp);
        push_ui(L);
        lua_getfield(L, -5, "store");
        if (lua_pcall(L, 4, 1, 0) == 0) lua_setfield(L, -2, "config");
        else { ml_log("[cfg] mod.config build failed for %s: %s", name, lua_tostring(L, -1)); lua_pop(L, 1); }
    }
}

// ── mod.config bridge: the raw namespaced value store (rml_mods.cfg, via config.c) ──
static int l_cfg_raw_get(lua_State *L) {
    const char *v = config_mod_get(luaL_checkstring(L, 1));
    if (v) lua_pushstring(L, v); else lua_pushnil(L);
    return 1;
}
static int l_cfg_raw_set(lua_State *L) { config_mod_set(luaL_checkstring(L, 1), luaL_optstring(L, 2, "")); return 0; }

// The mod.config factory: core/lua/config.lua (embedded) — parses a mod.toml [config] schema + [presets] and
// returns make_config(modid, toml, ui, store) / read_meta.  Chunk args (...) are the C raw get/set.  Runs in the
// global env, so its closures keep io/string/math even when called from a sandboxed mod.
extern const char rml_lua_config[];

static void config_lua_init(lua_State *L) {
    if (luaL_loadbuffer(L, rml_lua_config, strlen(rml_lua_config), "=config.lua") != 0) { ml_log("[cfg] config.lua load failed: %s", lua_tostring(L, -1)); lua_pop(L, 1); return; }
    lua_pushcfunction(L, l_cfg_raw_get);
    lua_pushcfunction(L, l_cfg_raw_set);
    if (lua_pcall(L, 2, 2, 0) != 0) { ml_log("[cfg] mod-config factory init failed: %s", lua_tostring(L, -1)); lua_pop(L, 1); return; }
    g_meta_ref     = luaL_ref(L, LUA_REGISTRYINDEX);   // read_meta   (top)
    g_mkconfig_ref = luaL_ref(L, LUA_REGISTRYINDEX);   // make_config (below it)
    ml_log("[cfg] mod.config ready (mod.toml [config] schema + rml_mods.cfg values); API %s", RML_API_VERSION);
}

// ── mod API-version gate: refuse a mod whose declared mod.toml [loader] api is incompatible ──
// Compatible iff same MAJOR (breaking axis) AND the mod's MINOR <= ours (we have the features it needs).
// Absent/unparseable-but-present handled by the caller.  Fills `reason` on refusal.
static int api_compatible(const char *want, char *reason, size_t rn) {
    int wmaj = RML_API_MAJOR, wmin = 0;
    if (want && *want && sscanf(want, "%d.%d", &wmaj, &wmin) < 1) { _snprintf(reason, rn, "unparseable api \"%s\"", want); return 0; }
    if (wmaj != RML_API_MAJOR) { _snprintf(reason, rn, "built for API major %d, loader is %s (breaking)", wmaj, RML_API_VERSION); return 0; }
    if (wmin > RML_API_MINOR)  { _snprintf(reason, rn, "needs API %d.%d, loader is %s", wmaj, wmin, RML_API_VERSION); return 0; }
    return 1;
}
// Read mod.toml [loader].api and check compatibility.  Returns 1 = load it, 0 = refuse (logs the reason).
static int mod_api_ok(const char *name, const char *dir) {
    if (g_meta_ref == LUA_NOREF) return 1;               // no parser (shouldn't happen) — don't block
    char tp[MAX_PATH]; _snprintf(tp, MAX_PATH, "%s\\mod.toml", dir);
    char apibuf[32] = ""; const char *want = NULL;
    lua_rawgeti(g_L, LUA_REGISTRYINDEX, g_meta_ref);
    lua_pushstring(g_L, tp);
    if (lua_pcall(g_L, 1, 1, 0) == 0) {
        if (lua_istable(g_L, -1)) {
            lua_getfield(g_L, -1, "api");
            if (lua_isstring(g_L, -1)) { _snprintf(apibuf, sizeof apibuf, "%s", lua_tostring(g_L, -1)); want = apibuf; }
            lua_pop(g_L, 1);
        }
    } else { ml_log("[lua] %s: mod.toml meta read error: %s", name, lua_tostring(g_L, -1)); }
    lua_pop(g_L, 1);
    char reason[128];
    if (!api_compatible(want, reason, sizeof reason)) {
        ml_log("[lua] REFUSED mod '%s' — %s. Set mod.toml [loader] api to a compatible version.", name, reason);
        return 0;
    }
    return 1;
}

int lh_init(void) {
    g_L = luaL_newstate();
    if (!g_L) { ml_log("[lua] luaL_newstate FAILED"); return 1; }
    luaL_openlibs(g_L);
    // Belt-and-suspenders: the lib is already built with LUAJIT_DISABLE_JIT, but
    // force the engine off at runtime too so no path ever JIT-compiles.
    luaJIT_setmode(g_L, 0, LUAJIT_MODE_ENGINE | LUAJIT_MODE_OFF);

    mem_init();                 // host base / PE ImageBase / ASLR delta
    mem_install_lua(g_L);       // the shared mod.mem table
    recet_bindings_register();  // mod.game.title / save / scene (core/lua/game.lua)
    gb_finalize_lua(g_L);       // the shared mod.game table (bindings registered before this)
    exec_init(g_L);             // the main-thread executor (mod.main / mod.on_frame)
    hooks_init(g_L);
    input_install_lua(g_L);     // the shared mod.input table
    sym_install_lua(g_L);       // the shared mod.sym table            // the chained hook registry (mod.hook.entry / typed / remove)
    config_lua_init(g_L);       // the mod.config factory (mod.toml [config] schema + rml_mods.cfg)
    lib_lua_init(g_L, "=fs.lua", rml_lua_fs);          // mod.fs / mod.steam (1.20)
    lib_lua_init(g_L, "=image.lua", rml_lua_image);    // mod.image (1.20)

    ml_log("[lua] LuaJIT up (%s, JIT off, FFI on)", LUAJIT_VERSION);
    return 0;
}

void lh_run_mod(const char *name, const char *dir, const char *init_lua_path) {
    if (!g_L) { ml_log("[lua] no state — skip mod %s", name); return; }

    if (!mod_api_ok(name, dir)) return;   // API-version gate: refuse an incompatible mod before running it

    // Load the chunk; a syntax error is caught here (not propagated).
    if (luaL_loadfile(g_L, init_lua_path) != 0) {
        ml_log("[lua] LOAD FAILED %s: %s", name, lua_tostring(g_L, -1));
        lua_pop(g_L, 1);
        return;
    }

    // Fresh sandbox environment: the mod's writes land here (mods don't clobber
    // each other's globals); reads fall through to _G via the metatable, so the
    // Lua stdlib (string/table/math/print/...) is available.  Lua 5.1 setfenv.
    lh_push_env(g_L, name, dir);
    lua_setfenv(g_L, -2);                                // setfenv(chunk, env)

    // Protected call — a runtime error is caught, the mod flagged, loader lives.
    if (lua_pcall(g_L, 0, 0, 0) != 0) {
        ml_log("[lua] RUNTIME ERROR %s: %s", name, lua_tostring(g_L, -1));
        lua_pop(g_L, 1);
        return;
    }
    g_mods_ok++;
    ml_log("[lua] mod ok: %s", name);
}

// Run a mod's setup.lua (bring-up, main thread, before the executor arms: no other Lua runs).  1 = ok; else `err`.
int lh_run_setup(const char *name, const char *dir, const char *setup_path, char *err, unsigned nerr) {
    if (err && nerr) err[0] = 0;
    if (!g_L) { if (err) _snprintf(err, nerr, "the Lua host is down"); return 0; }
    if (!mod_api_ok(name, dir)) { if (err) _snprintf(err, nerr, "the mod needs a different loader API version (see the log)"); return 0; }
    if (luaL_loadfile(g_L, setup_path) != 0) {
        if (err) _snprintf(err, nerr, "%s", lua_tostring(g_L, -1));
        lua_pop(g_L, 1);
        return 0;
    }
    lh_push_env(g_L, name, dir);
    lua_setfenv(g_L, -2);
    if (lua_pcall(g_L, 0, 2, 0) != 0) {
        if (err) _snprintf(err, nerr, "%s", lua_tostring(g_L, -1));
        lua_pop(g_L, 1);
        return 0;
    }
    int ok = 1;                                           // `return false[, "why"]` = a failure too
    if (lua_isboolean(g_L, -2) && !lua_toboolean(g_L, -2)) {
        ok = 0;
        if (err) _snprintf(err, nerr, "%s", lua_isstring(g_L, -1) ? lua_tostring(g_L, -1) : "the setup reported a failure");
    }
    lua_pop(g_L, 2);
    lua_gc(g_L, LUA_GCCOLLECT, 0);                        // setup works on big buffers: give them back before the game runs
    if (err && nerr) err[nerr - 1] = 0;
    return ok;
}

// The loader's own Steam finder (core/lua/fs.lua steam.app) for a mod's [setup] needs_steam_app: no mod code runs.
// 1 = found (found = its folder), 0 = not found (why: the finder's reason), -1 = the finder is unavailable.
int lh_steam_app_found(int appid, const char *dir, const char *marker, char *found, unsigned nfound, char *why, unsigned nwhy) {
    if (why && nwhy) why[0] = 0;
    if (found && nfound) found[0] = 0;
    if (!g_L) return -1;
    int top = lua_gettop(g_L), res = -1;
    for (int i = 0; i < g_nlib; i++) {
        if (strcmp(g_lib[i].name, "steam")) continue;
        lua_rawgeti(g_L, LUA_REGISTRYINDEX, g_lib[i].ref);
        lua_getfield(g_L, -1, "app");
        if (!lua_isfunction(g_L, -1)) break;
        lua_pushinteger(g_L, appid);
        lua_newtable(g_L);
        if (dir && *dir) { lua_pushstring(g_L, dir); lua_setfield(g_L, -2, "dir"); }
        if (marker && *marker) { lua_pushstring(g_L, marker); lua_setfield(g_L, -2, "marker"); }
        if (lua_pcall(g_L, 2, 2, 0) != 0) { if (why) _snprintf(why, nwhy, "%s", lua_tostring(g_L, -1)); break; }
        res = lua_istable(g_L, -2) ? 1 : 0;
        if (res && found) {
            lua_getfield(g_L, -2, "dir");
            if (lua_isstring(g_L, -1)) _snprintf(found, nfound, "%s", lua_tostring(g_L, -1));
            lua_pop(g_L, 1);
        }
        if (!res && why && lua_isstring(g_L, -1)) _snprintf(why, nwhy, "%s", lua_tostring(g_L, -1));
        break;
    }
    if (why && nwhy) why[nwhy - 1] = 0;
    if (found && nfound) found[nfound - 1] = 0;
    lua_settop(g_L, top);
    return res;
}

void lh_push_env(lua_State *L, const char *name, const char *dir) {
    lua_newtable(L);                                     // env
    push_mod_table(L, name, dir);                        // env, mod
    lua_setfield(L, -2, "mod");                          // env.mod = <table>
    lua_newtable(L);                                     // env, meta
    lua_getglobal(L, "_G");                              // env, meta, _G
    lua_setfield(L, -2, "__index");                      // meta.__index = _G
    lua_setmetatable(L, -2);                             // setmetatable(env, meta)
}

// The dev server's helpers (core/lua/dev.lua, embedded by core/embed.S).
extern const char rml_lua_dev[];
const char *lh_dev_lua(void) { return rml_lua_dev; }

lua_State *lh_state(void) { return g_L; }

void lh_shutdown(void) {
    config_mod_flush(1);   // persist any pending (debounced) mod-config changes before we go
    if (g_L) { lua_close(g_L); g_L = NULL; ml_log("[lua] state closed"); }
}
