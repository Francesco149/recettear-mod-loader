// core/assets.c — the asset layer: texture → path for the UI / sprite loader 0x47193c, load-time recolour
// (transform) and reload-by-path.  See assets.h.
#include <windows.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <stdio.h>

#include "assets.h"
#include "imgfile.h"
#include "recolor.h"
#include "MinHook.h"
#include "loader_internal.h"

#include "lua.h"
#include "lauxlib.h"

#define VA_LOAD_UI  0x47193cu   // void __cdecl (int group, int *slot, const char *path, int w, int h)
#define VA_D3DX_MEM 0x4cd30eu   // D3DXCreateTextureFromFileInMemoryEx (static d3dx8, stdcall, 15 args)
#define VA_TEX_FREE 0x4718d2u   // void __cdecl (IDirect3DTexture8 *): release + clear its slot + unregister (table 0x73a97e8)

typedef void (__cdecl *load_fn)(int, int *, const char *, int, int);
typedef void (__cdecl *free_fn)(void *);
typedef HRESULT (WINAPI *d3dx_fn)(void *, const void *, UINT, UINT, UINT, UINT, DWORD, DWORD, DWORD, DWORD, DWORD,
                                  DWORD, void *, void *, void **);
static load_fn g_orig;
static d3dx_fn g_d3dx_orig;

#define NMAP 4096   // open addressing on the texture pointer; retail holds a few hundred UI textures at once
typedef struct { const void *tex; char path[88]; } entry_t;
static entry_t g_map[NMAP];
static CRITICAL_SECTION g_cs;
static unsigned g_count;
static DWORD g_tls = TLS_OUT_OF_INDEXES;   // the path 0x47193c is loading on this thread (for the D3DX hook)

static unsigned slot_of(const void *p) { return (unsigned)(((uintptr_t)p >> 4) * 2654435761u) & (NMAP - 1); }
static void norm(char *d, const char *s, size_t n) {
    size_t k = 0;
    for (; s && s[k] && k < n - 1; k++) d[k] = s[k] == '\\' ? '/' : (char)tolower((unsigned char)s[k]);
    d[k] = 0;
}

static void put(const void *tex, const char *path) {
    if (!tex || !path) return;
    EnterCriticalSection(&g_cs);
    unsigned i = slot_of(tex), n = 0;
    while (g_map[i].tex && g_map[i].tex != tex && n++ < NMAP) i = (i + 1) & (NMAP - 1);
    if (n < NMAP) {
        if (!g_map[i].tex) g_count++;
        g_map[i].tex = tex;
        norm(g_map[i].path, path, sizeof g_map[i].path);
    }
    LeaveCriticalSection(&g_cs);
}

const char *assets_path(const void *tex) {
    if (!tex) return NULL;
    const char *r = NULL;
    EnterCriticalSection(&g_cs);
    unsigned i = slot_of(tex), n = 0;
    while (g_map[i].tex && n++ < NMAP) {
        if (g_map[i].tex == tex) { r = g_map[i].path[0] ? g_map[i].path : NULL; break; }
        i = (i + 1) & (NMAP - 1);
    }
    LeaveCriticalSection(&g_cs);
    return r;
}
// A texture the device just created at this address is not the file texture that lived there before (retail frees
// UI textures at scene changes / reloads; its 200 glyph textures are created one by one as text needs them).  Without
// this a glyph that reuses a freed HUD texture's address is taken for that HUD piece by the widescreen anchor table
// (seen: every "8" on the price dial's text pushed to the left edge).  The slot stays (probe chains), the path goes;
// the D3DX hook puts the new path right after for a file texture.
void assets_forget(const void *tex) {
    if (!tex || !g_count) return;
    EnterCriticalSection(&g_cs);
    unsigned i = slot_of(tex), n = 0;
    while (g_map[i].tex && n++ < NMAP) {
        if (g_map[i].tex == tex) {
            static int said;
            if (g_map[i].path[0] && said < 8) { said++; ml_log("[assets] address of freed %s reused by a new texture (path dropped)", g_map[i].path); }
            g_map[i].path[0] = 0; break;
        }
        i = (i + 1) & (NMAP - 1);
    }
    LeaveCriticalSection(&g_cs);
}
unsigned assets_count(void) { return g_count; }

// path → the slot it was last loaded into (retail's slots are static: {texture, w, h, group, ...}) + the path as
// retail spelled it (reload hands that back to retail's loader)
#define NSLOT 1024
static struct { int *slot; char path[88], orig[128]; } g_slots[NSLOT];
static unsigned g_nslots;
static void put_slot(int *slot, const char *orig) {
    const char *p = assets_path((const void *)(uintptr_t)slot[0]);
    if (!p) return;
    EnterCriticalSection(&g_cs);
    unsigned i = 0;
    while (i < g_nslots && strcmp(g_slots[i].path, p)) i++;
    if (i == g_nslots && g_nslots < NSLOT) { g_nslots++; strcpy(g_slots[i].path, p); }
    if (i < NSLOT) {
        g_slots[i].slot = slot;
        size_t k = 0;
        for (; orig[k] && k < sizeof g_slots[i].orig - 1; k++) g_slots[i].orig[k] = orig[k];
        g_slots[i].orig[k] = 0;
    }
    LeaveCriticalSection(&g_cs);
}
static int *slot_live(int *r, const char *k) {   // still holding that picture (slots get freed / reused)
    const char *cur = r && r[0] ? assets_path((const void *)(uintptr_t)r[0]) : NULL;
    return cur && !strcmp(cur, k) ? r : NULL;
}
int *assets_slot(const char *path) {
    char k[88];
    norm(k, path, sizeof k);
    int *r = NULL;
    EnterCriticalSection(&g_cs);
    for (unsigned i = 0; i < g_nslots; i++) if (!strcmp(g_slots[i].path, k)) { r = g_slots[i].slot; break; }
    LeaveCriticalSection(&g_cs);
    return slot_live(r, k);
}

// ---- recolour sets (mod.assets.recolor) -----------------------------------------------------------------------
#define NSETS 8
typedef struct { char id[48]; rr_rules *rules; rr_target t[RR_MAX_REGIONS]; } rset_t;
static rset_t g_sets[NSETS];
static unsigned g_transforms, g_transform_ms;

// called on the loading thread with the file bytes; returns a new buffer (caller frees) or NULL = untouched
static uint8_t *transform(const char *path, const void *src, size_t n, size_t *out_n) {
    uint8_t *out = NULL;
    EnterCriticalSection(&g_cs);
    for (int s = 0; s < NSETS; s++) {
        rset_t *q = &g_sets[s];
        if (!q->rules) continue;
        int im = rr_match(q->rules, path);
        if (im < 0) continue;
        int on = 0;
        for (int g = 0; g < rr_regions(q->rules); g++) on |= q->t[g].on;
        if (!on) continue;                       // every region Original: the untouched bytes
        DWORD t0 = GetTickCount();
        int w, h, kind;
        const uint8_t *cur = out ? out : (const uint8_t *)src;
        size_t curn = out ? *out_n : n;
        uint8_t *rgba = img_decode(cur, curn, &w, &h, &kind);
        if (!rgba) { ml_log("[assets] recolor %s: %s not a TGA / BMP it can read", q->id, path); continue; }
        uint8_t *seg = malloc((size_t)w * h), *wt = malloc((size_t)w * h);
        if (seg && wt) {
            rr_segment(q->rules, im, rgba, w, h, seg, wt);
            if (rr_apply(q->rules, seg, wt, rgba, w, h, q->t)) {
                size_t nn = 0;
                uint8_t *enc = img_encode(rgba, w, h, kind, &nn);
                if (enc) { free(out); out = enc; *out_n = nn; }
            }
        }
        free(seg); free(wt); free(rgba);
        g_transforms++;
        g_transform_ms += GetTickCount() - t0;
    }
    LeaveCriticalSection(&g_cs);
    return out;
}

static HRESULT WINAPI d3dx_detour(void *dev, const void *src, UINT n, UINT w, UINT h, UINT mips, DWORD usage,
                                  DWORD fmt, DWORD pool, DWORD filter, DWORD mipf, DWORD key, void *info,
                                  void *pal, void **tex) {
    const char *path = g_tls != TLS_OUT_OF_INDEXES ? (const char *)TlsGetValue(g_tls) : NULL;
    if (path && src && n) {
        size_t nn = 0;
        uint8_t *buf = transform(path, src, n, &nn);
        if (buf) {
            HRESULT hr = g_d3dx_orig(dev, buf, (UINT)nn, w, h, mips, usage, fmt, pool, filter, mipf, key, info, pal, tex);
            free(buf);
            return hr;
        }
    }
    return g_d3dx_orig(dev, src, n, w, h, mips, usage, fmt, pool, filter, mipf, key, info, pal, tex);
}

static void __cdecl load_detour(int key, int *slot, const char *path, int w, int h) {
    char k[128];
    norm(k, path, sizeof k);
    void *prev = g_tls != TLS_OUT_OF_INDEXES ? TlsGetValue(g_tls) : NULL;
    if (g_tls != TLS_OUT_OF_INDEXES) TlsSetValue(g_tls, k);
    g_orig(key, slot, path, w, h);
    if (g_tls != TLS_OUT_OF_INDEXES) TlsSetValue(g_tls, prev);
    if (slot && slot[0] && path) { put((const void *)(uintptr_t)slot[0], path); put_slot(slot, path); }
}

static int glob_match(const char *g, const char *s) {
    for (; *g; g++, s++) {
        if (*g == '*') {
            for (g++; ; s++) { if (glob_match(g, s)) return 1; if (!*s) return 0; }
        }
        if (!*s || (*g != '?' && *g != *s)) return 0;
    }
    return !*s;
}

// re-run retail's loader for every resident slot whose path matches (main thread only: device + Lua's thread)
int assets_reload(const char *glob) {
    if (!g_orig) return 0;
    char g[128];
    norm(g, glob, sizeof g);
    struct { int *slot; char orig[128], path[88]; } todo[64];
    int n = 0;
    EnterCriticalSection(&g_cs);
    for (unsigned i = 0; i < g_nslots && n < 64; i++)
        if (glob_match(g, g_slots[i].path)) {
            todo[n].slot = g_slots[i].slot;
            strcpy(todo[n].orig, g_slots[i].orig); strcpy(todo[n].path, g_slots[i].path);
            n++;
        }
    LeaveCriticalSection(&g_cs);
    int done = 0;
    for (int i = 0; i < n; i++) {
        int *s = slot_live(todo[i].slot, todo[i].path);
        if (!s) continue;
        int grp = s[3], w = s[1], h = s[2];
        ((free_fn)VA_TEX_FREE)((void *)(uintptr_t)s[0]);       // release + unregister (else the table fills)
        load_detour(grp, s, todo[i].orig, w, h);
        if (s[0]) done++;
        else ml_log("[assets] reload %s: retail's loader left the slot empty", todo[i].orig);
    }
    return done;
}

// ---- Lua: mod.assets ------------------------------------------------------------------------------------------
static int l_slot(lua_State *L) {
    int *s = assets_slot(luaL_checkstring(L, 1));
    if (s) lua_pushnumber(L, (lua_Number)(uintptr_t)s); else lua_pushnil(L);
    return 1;
}
static int l_path(lua_State *L) {
    const char *p = assets_path((const void *)(uintptr_t)(uint32_t)luaL_checknumber(L, 1));
    if (p) lua_pushstring(L, p); else lua_pushnil(L);
    return 1;
}
static rset_t *set_find(const char *id, int create) {
    rset_t *free_q = NULL;
    for (int s = 0; s < NSETS; s++) {
        if (g_sets[s].rules && !strcmp(g_sets[s].id, id)) return &g_sets[s];
        if (!g_sets[s].rules && !free_q) free_q = &g_sets[s];
    }
    return create ? free_q : NULL;
}
static void push_regions(lua_State *L, const rr_rules *r) {
    lua_newtable(L);
    int k = 0;
    for (int g = 0; g < rr_regions(r); g++) {
        if (rr_region_hidden(r, g)) continue;
        lua_newtable(L);
        lua_pushstring(L, rr_region_id(r, g));   lua_setfield(L, -2, "id");
        lua_pushstring(L, rr_region_name(r, g)); lua_setfield(L, -2, "name");
        lua_rawseti(L, -2, ++k);
    }
}
// mod.assets.recolor(id, rules_text) → regions {{id, name}…}, images {glob…} | nil, err
static int l_recolor(lua_State *L) {
    const char *id = luaL_checkstring(L, 1), *text = luaL_checkstring(L, 2);
    char err[200];
    rr_rules *r = rr_parse(text, err, sizeof err);
    if (!r) { lua_pushnil(L); lua_pushstring(L, err); return 2; }
    EnterCriticalSection(&g_cs);
    rset_t *q = set_find(id, 1);
    if (!q) { LeaveCriticalSection(&g_cs); rr_free(r); lua_pushnil(L); lua_pushstring(L, "too many recolour sets"); return 2; }
    rr_free(q->rules);
    memset(q, 0, sizeof *q);
    snprintf(q->id, sizeof q->id, "%s", id);
    q->rules = r;
    LeaveCriticalSection(&g_cs);
    push_regions(L, r);
    lua_newtable(L);
    for (int i = 0; i < rr_images(r); i++) { lua_pushstring(L, rr_image_glob(r, i)); lua_rawseti(L, -2, i + 1); }
    ml_log("[assets] recolor set %s: %d regions, %d image rules", id, rr_regions(r), rr_images(r));
    return 2;
}
static int hexval(const char *s, float *L, float *a, float *b) {
    if (!s) return 0;
    if (*s == '#') s++;
    if (strlen(s) != 6) return 0;
    for (int i = 0; i < 6; i++) if (!isxdigit((unsigned char)s[i])) return 0;
    unsigned v = (unsigned)strtoul(s, NULL, 16);
    rr_rgb_to_lab((int)(v >> 16) & 255, (int)(v >> 8) & 255, (int)v & 255, L, a, b);
    return 1;
}
// mod.assets.recolor_set(id, {region = "#rrggbb" | false…}) — regions left out (or false / "original") stay
// original; applies to pictures loaded from now on (mod.assets.reload for resident ones)
static int l_recolor_set(lua_State *L) {
    const char *id = luaL_checkstring(L, 1);
    luaL_checktype(L, 2, LUA_TTABLE);
    EnterCriticalSection(&g_cs);
    rset_t *q = set_find(id, 0);
    if (!q) { LeaveCriticalSection(&g_cs); return luaL_error(L, "recolor_set: no set %s (mod.assets.recolor first)", id); }
    rr_target t[RR_MAX_REGIONS];
    memset(t, 0, sizeof t);
    int on = 0;
    for (int g = 0; g < rr_regions(q->rules); g++) {
        lua_getfield(L, 2, rr_region_id(q->rules, g));
        if (lua_type(L, -1) == LUA_TSTRING && hexval(lua_tostring(L, -1), &t[g].L, &t[g].a, &t[g].b)) { t[g].on = 1; on++; }
        lua_pop(L, 1);
    }
    memcpy(q->t, t, sizeof t);
    LeaveCriticalSection(&g_cs);
    lua_pushinteger(L, on);
    return 1;
}
// mod.assets.reload(glob) → slots reloaded (resident pictures whose path matches; main thread)
static int l_reload(lua_State *L) { lua_pushinteger(L, assets_reload(luaL_checkstring(L, 1))); return 1; }
// mod.assets.hash(path) → FNV-1a of the resident texture's level-0 texels (+ w, h, format), or nil: tests prove
// "Original" = the untouched texture and a recolour survives reloads / device resets
static int l_hash(lua_State *L) {
    int *s = assets_slot(luaL_checkstring(L, 1));
    void **tex = s && s[0] ? (void **)(uintptr_t)s[0] : NULL;
    if (!tex) { lua_pushnil(L); return 1; }
    void **vt = *(void ***)tex;
    typedef HRESULT (WINAPI *desc_fn)(void *, UINT, DWORD *);
    typedef HRESULT (WINAPI *lock_fn)(void *, UINT, void *, const RECT *, DWORD);
    typedef HRESULT (WINAPI *unlock_fn)(void *, UINT);
    DWORD d[8];   // D3DSURFACE_DESC (d3d8): Format Type Usage Pool Size MultiSample Width Height
    if (((desc_fn)vt[14])(tex, 0, d) != 0) { lua_pushnil(L); return 1; }
    unsigned bpp = d[0] == 20 ? 3 : (d[0] == 21 || d[0] == 22) ? 4 : (d[0] >= 23 && d[0] <= 26) ? 2 : 0;
    if (!bpp) { lua_pushnil(L); return 1; }
    struct { INT pitch; void *bits; } lr;
    if (((lock_fn)vt[16])(tex, 0, &lr, NULL, 0x10 /* READONLY */) != 0) { lua_pushnil(L); return 1; }
    uint32_t hsh = 2166136261u;
    for (DWORD y = 0; y < d[7]; y++) {
        const uint8_t *row = (const uint8_t *)lr.bits + (size_t)lr.pitch * y;
        for (DWORD x = 0; x < d[6] * bpp; x++) { hsh ^= row[x]; hsh *= 16777619u; }
    }
    ((unlock_fn)vt[17])(tex, 0);
    char buf[64];
    snprintf(buf, sizeof buf, "%08x %lux%lu f%lu", hsh, (unsigned long)d[6], (unsigned long)d[7], (unsigned long)d[0]);
    lua_pushstring(L, buf);
    return 1;
}
// ---- mod.assets.load / free (API 1.16): a game picture loaded on demand into a loader-owned slot ----------------
// Retail's own loader (0x47193c through load_detour: loose file, then the archives; recolour sets apply) into a slot
// of group RML_GROUP, which retail never frees by group (its group frees are 1..17 and 0..29).  Retail's loader shows a
// MessageBox for a missing file and for a full texture table (200 entries, 0x47183b): both are checked first.
#define VA_TEX_REG   0x47183bu   // int __cdecl (int *slot): registers the slot in the table 0x73a97e8
#define VA_STORAGE   0x4346bfu   // int __cdecl (const char *path, void *buf): archive read → bytes (0 = not there)
#define TEX_TABLE    0x73a97e8u
#define TEX_TABLE_N  200
#define RML_GROUP    0x52
#define NMODSLOT     32
static int g_modslot[NMODSLOT][4];
typedef int (__cdecl *storage_fn)(const char *, void *);
static int table_free(void) {
    int n = 0;
    for (int i = 0; i < TEX_TABLE_N; i++) if (((volatile int *)TEX_TABLE)[i] == 0) n++;
    return n;
}
static int file_exists(const char *path, int w, int h) {
    FILE *f = fopen(path, "rb");
    if (f) { fclose(f); return 1; }
    void *buf = malloc((size_t)8 * w * h);      // retail's own buffer size for this read
    if (!buf) return 0;
    int n = ((storage_fn)VA_STORAGE)(path, buf);
    free(buf);
    return n > 0;
}
// the opaque rectangle of a 32-bit texture (alpha > 16), for framing a standee; 0 = not a format it reads
static int tex_bbox(void *tex, int r[4]) {
    void **vt = *(void ***)tex;
    typedef HRESULT (WINAPI *desc_fn)(void *, UINT, DWORD *);
    typedef HRESULT (WINAPI *lock_fn)(void *, UINT, void *, const RECT *, DWORD);
    typedef HRESULT (WINAPI *unlock_fn)(void *, UINT);
    DWORD d[8];
    if (((desc_fn)vt[14])(tex, 0, d) != 0 || d[0] != 21 /* A8R8G8B8 */) return 0;
    struct { INT pitch; void *bits; } lr;
    if (((lock_fn)vt[16])(tex, 0, &lr, NULL, 0x10) != 0) return 0;
    int x0 = (int)d[6], y0 = (int)d[7], x1 = -1, y1 = -1;
    for (int y = 0; y < (int)d[7]; y++) {
        const uint8_t *row = (const uint8_t *)lr.bits + (size_t)lr.pitch * y;
        for (int x = 0; x < (int)d[6]; x++)
            if (row[4 * x + 3] > 16) {
                if (x < x0) x0 = x;
                if (x > x1) x1 = x;
                if (y < y0) y0 = y;
                y1 = y;
            }
    }
    ((unlock_fn)vt[17])(tex, 0);
    if (x1 < 0) return 0;
    r[0] = x0; r[1] = y0; r[2] = x1 + 1; r[3] = y1 + 1;
    return 1;
}
// mod.assets.load(path, w, h) → slot, {x0, y0, x1, y1} (opaque rect, 32-bit pictures) | nil, err.  w / h = the picture's
// size (retail passes them to D3DX).  Main thread only.  The same path again returns the slot it is already in.
static int l_load(lua_State *L) {
    const char *path = luaL_checkstring(L, 1);
    int w = (int)luaL_checkinteger(L, 2), h = (int)luaL_checkinteger(L, 3);
    if (!g_orig) { lua_pushnil(L); lua_pushliteral(L, "asset layer off"); return 2; }
    if (w <= 0 || h <= 0 || w > 2048 || h > 2048) { lua_pushnil(L); lua_pushliteral(L, "bad size"); return 2; }
    if (!*(void **)0x73dfcbcu) { lua_pushnil(L); lua_pushliteral(L, "no device"); return 2; }
    int *s = assets_slot(path);
    if (!s) {
        int k = -1;
        for (int i = 0; i < NMODSLOT; i++) if (!g_modslot[i][0]) { k = i; break; }
        if (k < 0) { lua_pushnil(L); lua_pushliteral(L, "all mod slots in use (free some)"); return 2; }
        if (table_free() < 16) { lua_pushnil(L); lua_pushliteral(L, "retail's texture table is nearly full"); return 2; }
        if (!file_exists(path, w, h)) { lua_pushnil(L); lua_pushliteral(L, "no such file"); return 2; }
        s = g_modslot[k];
        load_detour(RML_GROUP, s, path, w, h);
        if (!s[0]) { lua_pushnil(L); lua_pushliteral(L, "retail's loader left the slot empty"); return 2; }
    }
    lua_pushnumber(L, (lua_Number)(uintptr_t)s);
    int r[4];
    if (tex_bbox((void *)(uintptr_t)s[0], r)) {
        lua_createtable(L, 4, 0);
        for (int i = 0; i < 4; i++) { lua_pushinteger(L, r[i]); lua_rawseti(L, -2, i + 1); }
    } else lua_pushnil(L);
    return 2;
}
// mod.assets.free(slot) → true: a slot load() gave (retail's own free: release + unregister)
static int l_free(lua_State *L) {
    int *s = (int *)(uintptr_t)(uint32_t)luaL_checknumber(L, 1);
    for (int i = 0; i < NMODSLOT; i++)
        if (s == g_modslot[i]) {
            if (s[0]) ((free_fn)VA_TEX_FREE)((void *)(uintptr_t)s[0]);
            s[0] = 0;
            lua_pushboolean(L, 1);
            return 1;
        }
    lua_pushboolean(L, 0);
    return 1;
}
// mod.assets.stats() → {textures, transforms, transform_ms}
static int l_stats(lua_State *L) {
    lua_newtable(L);
    lua_pushinteger(L, g_count);        lua_setfield(L, -2, "textures");
    lua_pushinteger(L, g_transforms);   lua_setfield(L, -2, "transforms");
    lua_pushinteger(L, g_transform_ms); lua_setfield(L, -2, "transform_ms");
    return 1;
}
void assets_push_lua(lua_State *L) {
    lua_newtable(L);
    lua_pushcfunction(L, l_slot);        lua_setfield(L, -2, "slot");
    lua_pushcfunction(L, l_path);        lua_setfield(L, -2, "path");
    lua_pushcfunction(L, l_recolor);     lua_setfield(L, -2, "recolor");
    lua_pushcfunction(L, l_recolor_set); lua_setfield(L, -2, "recolor_set");
    lua_pushcfunction(L, l_reload);      lua_setfield(L, -2, "reload");
    lua_pushcfunction(L, l_stats);       lua_setfield(L, -2, "stats");
    lua_pushcfunction(L, l_hash);        lua_setfield(L, -2, "hash");
    lua_pushcfunction(L, l_load);        lua_setfield(L, -2, "load");
    lua_pushcfunction(L, l_free);        lua_setfield(L, -2, "free");
}

void assets_install(void) {
    static int done;
    if (done) return;
    done = 1;
    InitializeCriticalSection(&g_cs);
    g_tls = TlsAlloc();
    MH_STATUS s = MH_Initialize();
    if (s != MH_OK && s != MH_ERROR_ALREADY_INITIALIZED) { ml_log("[assets] MH_Initialize failed (%d)", s); return; }
    if (MH_CreateHook((void *)VA_LOAD_UI, (void *)load_detour, (void **)&g_orig) != MH_OK ||
        MH_EnableHook((void *)VA_LOAD_UI) != MH_OK) {
        ml_log("[assets] hook on the UI texture loader 0x%08x failed", VA_LOAD_UI);
        g_orig = NULL;
        return;
    }
    if (MH_CreateHook((void *)VA_D3DX_MEM, (void *)d3dx_detour, (void **)&g_d3dx_orig) != MH_OK ||
        MH_EnableHook((void *)VA_D3DX_MEM) != MH_OK) {
        ml_log("[assets] hook on D3DXCreateTextureFromFileInMemoryEx 0x%08x failed: no transforms", VA_D3DX_MEM);
        g_d3dx_orig = NULL;
    }
    ml_log("[assets] UI texture loader 0x%08x hooked (texture -> path, transforms%s)", VA_LOAD_UI,
           g_d3dx_orig ? "" : " OFF");
}
