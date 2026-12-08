// core/setup.c — first-time setup for mods: the source-game check, consent, progress (the screens: core/bootui.c).
// See setup.h for the model.  Ported from sotes-mod-loader core/setup.c (api 1.11 + 0.1.2's needs_steam_app); the boot
// gate is gone (bring-up already runs on the game's main thread, before its first device), and needs_steam_app /
// needs_dir / needs_marker take lists (several Steam apps of one game: the first one found wins).
#include "loader_internal.h"
#include "setup.h"
#include "config.h"
#include "lua_host.h"
#include "bootui.h"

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

// ── mod.setup (Lua) ──────────────────────────────────────────────────────────────────────────────────────
static int g_running;   // a setup.lua is executing
int setup_running(void) { return g_running; }
static int l_progress(lua_State *L) {
    double f = lua_isnumber(L, 1) ? lua_tonumber(L, 1) : -1;
    const char *t = lua_isstring(L, 2) ? lua_tostring(L, 2) : NULL;
    bootui_progress(f, t);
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
        BootAsk q = { title, name, mver, authors, dir, summary };
        ml_log("[setup] %s: asking for consent (setup version %s)", name, ver);
        if (!bootui_ask(&q)) { ml_log("[setup] %s: declined — the mod is skipped this session", name); return 0; }
        ml_log("[setup] %s: consent given", name);
    } else {
        ml_log("[setup] %s: pre-approved by rml_loader.cfg setup_trust (no dialog)", name);
    }

    char pt[200], err[700] = "";
    _snprintf(pt, sizeof pt, "Setting up \xe2\x80\x9c%s\xe2\x80\x9d", title);
    pt[sizeof pt - 1] = 0;
    bootui_progress_open(pt);
    g_running = 1;
    DWORD t0 = GetTickCount();
    int ok = lh_run_setup(name, dir, sp, err, sizeof err);
    g_running = 0;
    bootui_progress_close();
    if (!ok) {
        ml_log("[setup] %s: FAILED after %lu ms: %s", name, (unsigned long)(GetTickCount() - t0), err);
        if (!silent) {
            char head[300], text[1400];
            _snprintf(head, sizeof head, "The setup of \xe2\x80\x9c%s\xe2\x80\x9d did not finish", title);
            head[sizeof head - 1] = 0;
            _snprintf(text, sizeof text,
                "%s\n\nThe game starts without this mod. The setup is offered again next time.\n"
                "(Details: rml.log beside the game.)", err);
            text[sizeof text - 1] = 0;
            bootui_note(head, text);
        }
        return 0;
    }
    if (!state_write(name, ver)) ml_log("[setup] %s: could not record the setup state (it will run again next time)", name);
    ml_log("[setup] %s: done in %lu ms (setup version %s)", name, (unsigned long)(GetTickCount() - t0), ver);
    return 1;
}
