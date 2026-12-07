// core/assets.c — the asset layer: texture → path for the UI / sprite loader 0x47193c, load-time recolour
// (transform) and reload-by-path.  See assets.h.
#include <windows.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <stdio.h>

#include "assets.h"
#include "widebg.h"
#include "imgfile.h"
#include "recolor.h"
#include "MinHook.h"
#include "loader_internal.h"
#include "executor.h"

#include "lua.h"
#include "lauxlib.h"

#define VA_LOAD_UI  0x47193cu   // void __cdecl (int group, int *slot, const char *path, int w, int h)
#define VA_D3DX_MEM 0x4cd30eu   // D3DXCreateTextureFromFileInMemoryEx (static d3dx8, stdcall, 15 args)
#define VA_TEX_FREE 0x4718d2u   // void __cdecl (IDirect3DTexture8 *): release + clear its slot + unregister (table 0x73a97e8)
#define VA_LOAD_MESH 0x471b24u  // void __cdecl (int *slot, char *path): a mesh's texture (archives only; .tga -> .bmp swap)

typedef void (__cdecl *load_fn)(int, int *, const char *, int, int);
typedef void (__cdecl *mesh_fn)(int *, char *);
static mesh_fn g_mesh_orig;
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

// ---- replacements (mod.assets.replace, API 1.20): a game picture's bytes swapped for a file's ---------------------
// Keyed by the normalised game path; the bytes are read once on the main thread and handed to D3DX in place of what
// retail read (loose file / archives), on whatever thread loads it.  w / h > 0 = the texture size retail asks D3DX
// for (and writes into the slot) instead of the caller's.
#define NREPL 96
typedef struct { char path[88]; uint8_t *bytes; size_t n; int w, h; unsigned hits; } repl_t;
static repl_t g_repl[NREPL];
static unsigned g_nrepl;
// caller holds g_cs
static repl_t *repl_find(const char *k) {
    for (unsigned i = 0; i < NREPL; i++) if (g_repl[i].bytes && !strcmp(g_repl[i].path, k)) return &g_repl[i];
    return NULL;
}
// the bytes for path k (a malloc'd copy the caller frees) or NULL; *w / *h the size override (0 = none)
static uint8_t *repl_take(const char *k, size_t *n, int *w, int *h) {
    uint8_t *r = NULL;
    if (!g_nrepl) return NULL;
    EnterCriticalSection(&g_cs);
    repl_t *q = repl_find(k);
    if (q && (r = malloc(q->n)) != NULL) { memcpy(r, q->bytes, q->n); *n = q->n; if (w) *w = q->w; if (h) *h = q->h; q->hits++; }
    LeaveCriticalSection(&g_cs);
    return r;
}
static int repl_dims(const char *k, int *w, int *h) {
    int ok = 0;
    if (!g_nrepl) return 0;
    EnterCriticalSection(&g_cs);
    repl_t *q = repl_find(k);
    if (q && q->w > 0 && q->h > 0) { *w = q->w; *h = q->h; ok = 1; }
    LeaveCriticalSection(&g_cs);
    return ok;
}

// ---- HD pictures (mod.assets.hd, S9): <dir><game path>.png at N× the texels, the logical size kept ----------------
// A UI / sprite load (0x47193c) whose path has a file in the HD folder gets that file's bytes, created at N× the size
// retail asks D3DX for; afterwards the slot gets back the size the original would have had (the UVs divide by it), so
// retail draws the same rectangles from a sharper texture.  A recolour transform (wardrobe) wins over HD.
static char g_hd_dir[MAX_PATH];
static unsigned g_hd_hits, g_hd_miss;
static __thread int t_hd_w, t_hd_h;   // the logical size of the HD load in flight on this thread (0 = none)
static unsigned pow2(unsigned v) { unsigned p = 1; while (p < v) p <<= 1; return p; }
// the picture's own size from its header (BMP / TGA / PNG), 0 = unknown
static int pic_dims(const uint8_t *b, size_t n, int *w, int *h) {
    if (n > 26 && b[0] == 'B' && b[1] == 'M') { *w = *(const int32_t *)(b + 18); *h = abs(*(const int32_t *)(b + 22)); return *w > 0; }
    if (n > 24 && b[0] == 0x89 && b[1] == 'P') { *w = b[16] << 24 | b[17] << 16 | b[18] << 8 | b[19]; *h = b[20] << 24 | b[21] << 16 | b[22] << 8 | b[23]; return *w > 0; }
    if (n > 18 && (b[2] == 2 || b[2] == 10 || b[2] == 3 || b[2] == 11)) { *w = b[12] | b[13] << 8; *h = b[14] | b[15] << 8; return *w > 0; }
    return 0;
}
const char *assets_hd_dir(void) { return g_hd_dir; }
static uint8_t *hd_take(const char *k, size_t *n) {
    if (!g_hd_dir[0]) return NULL;
    char f[MAX_PATH * 2];
    _snprintf(f, sizeof f, "%s%s.png", g_hd_dir, k);
    f[sizeof f - 1] = 0;
    for (char *c = f; *c; c++) if (*c == '/') *c = '\\';
    FILE *fp = fopen(f, "rb");
    if (!fp) { g_hd_miss++; return NULL; }
    fseek(fp, 0, SEEK_END);
    long sz = ftell(fp);
    fseek(fp, 0, SEEK_SET);
    uint8_t *b = sz > 24 && sz < (128 << 20) ? malloc((size_t)sz) : NULL;
    if (b && fread(b, 1, (size_t)sz, fp) != (size_t)sz) { free(b); b = NULL; }
    fclose(fp);
    if (b) { *n = (size_t)sz; g_hd_hits++; }
    return b;
}

static HRESULT WINAPI d3dx_detour(void *dev, const void *src, UINT n, UINT w, UINT h, UINT mips, DWORD usage,
                                  DWORD fmt, DWORD pool, DWORD filter, DWORD mipf, DWORD key, void *info,
                                  void *pal, void **tex) {
    const char *path = g_tls != TLS_OUT_OF_INDEXES ? (const char *)TlsGetValue(g_tls) : NULL;
    if (path && src && n) {
        size_t rn = 0;
        int rw = 0, rh = 0;
        uint8_t *rb = repl_take(path, &rn, &rw, &rh);
        if (rb) { src = rb; n = (UINT)rn; if (rw > 0 && rh > 0) { w = (UINT)rw; h = (UINT)rh; } }
        size_t nn = 0;
        uint8_t *buf = transform(path, src, n, &nn);
        size_t hn = 0;
        uint8_t *hb = !buf && !rb ? hd_take(path, &hn) : NULL;
        int ow, oh, hw, hh;
        if (hb && pic_dims((const uint8_t *)src, n, &ow, &oh) && pic_dims(hb, hn, &hw, &hh) && hw % ow == 0 && hw / ow >= 2 &&
            hh == oh * (hw / ow)) {
            int sc = hw / ow;
            UINT lw = w ? w : pow2((unsigned)ow), lh = h ? h : pow2((unsigned)oh);
            HRESULT hr = g_d3dx_orig(dev, hb, (UINT)hn, lw * sc, lh * sc, mips, usage, fmt, pool, filter, mipf, key, info, pal, tex);
            free(hb);
            if (SUCCEEDED(hr)) { t_hd_w = (int)lw; t_hd_h = (int)lh; return hr; }
            g_hd_hits--; g_hd_miss++;
        } else free(hb);
        if (!buf && rb) {
            HRESULT hr = g_d3dx_orig(dev, rb, (UINT)rn, w, h, mips, usage, fmt, pool, filter, mipf, key, info, pal, tex);
            free(rb);
            return hr;
        }
        free(rb);   // transform() made its own buffer from it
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
    // retail sizes its read buffer from w / h (w·h·8 for the ORIGINAL file): they stay; a replacement's own size goes to
    // D3DX (d3dx_detour) and into the slot afterwards (the UVs divide by slot[1] / slot[2])
    t_hd_w = t_hd_h = 0;
    g_orig(key, slot, path, w, h);
    if (g_tls != TLS_OUT_OF_INDEXES) TlsSetValue(g_tls, prev);
    if (slot && slot[0] && t_hd_w) { slot[1] = t_hd_w; slot[2] = t_hd_h; }   // HD: retail's logical size
    t_hd_w = t_hd_h = 0;
    int rw, rh;
    if (slot && slot[0] && repl_dims(k, &rw, &rh)) { slot[1] = rw; slot[2] = rh; }
    if (slot && slot[0] && path) { put((const void *)(uintptr_t)slot[0], path); put_slot(slot, path); }
}

static void __cdecl mesh_detour(int *slot, char *path) {
    char k[128];
    norm(k, path, sizeof k);
    void *prev = g_tls != TLS_OUT_OF_INDEXES ? TlsGetValue(g_tls) : NULL;
    if (g_tls != TLS_OUT_OF_INDEXES) TlsSetValue(g_tls, k);
    g_mesh_orig(slot, path);
    if (g_tls != TLS_OUT_OF_INDEXES) TlsSetValue(g_tls, prev);
    if (slot && slot[0]) put((const void *)(uintptr_t)slot[0], k);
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

// Retail links the single-threaded CRT (no stream / heap locks: no _lock, _mtinit in the exe) and does its file IO on
// ONE thread at a time: while a stage / dialogue load runs on its worker (nowload 0x6a49958, dialogue load 0x6a49960)
// the engine thread must not enter retail's loader — two threads in one FILE table read each other's bytes (seen
// 2026-12-07 on the Deck: Exit Game inside a mod dungeon → the variants revert at the title while it loads → "left
// the slot empty", then an AV in the archive decompressor 0x4349e5).  A reload asked for then waits for the load to end.
#define VA_NOWLOAD   0x6a49958u
#define VA_NOWLOAD2  0x6a49960u
static int retail_loading(void) { return *(volatile int *)VA_NOWLOAD != 0 || *(volatile int *)VA_NOWLOAD2 != 0; }
static char g_defer[64][128];
static int g_ndefer, g_defer_job;
static void defer_tick(void *u) {
    (void)u;
    if (!g_ndefer || retail_loading()) return;
    char q[64][128];
    int n = g_ndefer;
    memcpy(q, g_defer, sizeof q[0] * (size_t)n);
    g_ndefer = 0;
    int done = 0;
    for (int i = 0; i < n; i++) done += assets_reload(q[i]);
    ml_log("[assets] %d deferred reload(s) after the load: %d slot(s)", n, done);
}

// re-run retail's loader for every resident slot whose path matches (main thread only: device + Lua's thread)
int assets_reload(const char *glob) {
    if (!g_orig) return 0;
    char g[128];
    norm(g, glob, sizeof g);
    if (retail_loading()) {
        for (int i = 0; i < g_ndefer; i++) if (!strcmp(g_defer[i], g)) return 0;
        if (g_ndefer < 64) strcpy(g_defer[g_ndefer++], g);
        if (!g_defer_job) { g_defer_job = 1; exec_on_ev_c(EXEC_EV_TICK, defer_tick, NULL); }
        return 0;
    }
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
    widebg_flush();   // a finished HD pack is announced by a reload: the strips pick their files again too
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
        if (retail_loading()) { lua_pushnil(L); lua_pushliteral(L, "retail is loading (try again after it)"); return 2; }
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
// mod.assets.replace(path, file | nil [, w, h]) → true | nil, err: from now on retail's loads of the game picture
// `path` (UI / sprite loader 0x47193c and mesh textures 0x471b24) get the bytes of `file` (any format D3DX reads:
// TGA / BMP / PNG / DDS); w / h = the texture size to create (default: the size retail asks for).  nil = retail's
// bytes again.  Resident pictures keep theirs until mod.assets.reload(path).
static int l_replace(lua_State *L) {
    char k[88];
    norm(k, luaL_checkstring(L, 1), sizeof k);
    int w = (int)luaL_optinteger(L, 3, 0), h = (int)luaL_optinteger(L, 4, 0);
    uint8_t *bytes = NULL;
    size_t n = 0;
    if (!lua_isnoneornil(L, 2)) {
        const char *file = luaL_checkstring(L, 2);
        FILE *f = fopen(file, "rb");
        if (!f) { lua_pushnil(L); lua_pushfstring(L, "cannot open %s", file); return 2; }
        fseek(f, 0, SEEK_END);
        long sz = ftell(f);
        fseek(f, 0, SEEK_SET);
        if (sz <= 0 || sz > (64 << 20) || !(bytes = malloc((size_t)sz)) || fread(bytes, 1, (size_t)sz, f) != (size_t)sz) {
            fclose(f); free(bytes);
            lua_pushnil(L); lua_pushfstring(L, "cannot read %s", file); return 2;
        }
        fclose(f);
        n = (size_t)sz;
    }
    EnterCriticalSection(&g_cs);
    repl_t *q = repl_find(k);
    if (!q && bytes) for (unsigned i = 0; i < NREPL; i++) if (!g_repl[i].bytes) { q = &g_repl[i]; g_nrepl++; break; }
    if (!q) {
        LeaveCriticalSection(&g_cs);
        free(bytes);
        if (!lua_isnoneornil(L, 2)) { lua_pushnil(L); lua_pushliteral(L, "too many replacements"); return 2; }
        lua_pushboolean(L, 1);
        return 1;
    }
    free(q->bytes);
    if (bytes) { snprintf(q->path, sizeof q->path, "%s", k); q->bytes = bytes; q->n = n; q->w = w; q->h = h; q->hits = 0; }
    else { memset(q, 0, sizeof *q); g_nrepl--; }
    LeaveCriticalSection(&g_cs);
    lua_pushboolean(L, 1);
    return 1;
}
// mod.assets.extract(path) → bytes | nil, err: a game file as retail reads it (the loose file beside the exe first, then
// the archives: bmpdata.bin, lnkdatas.bin — 0x434585 size / 0x4346bf read).  Main thread.
#define VA_STORAGE_SIZE 0x434585u   // int __cdecl (const char *path): unpacked size, 0 = not there
static int l_extract(lua_State *L) {
    const char *path = luaL_checkstring(L, 1);
    FILE *f = fopen(path, "rb");
    if (f) {
        fseek(f, 0, SEEK_END);
        long sz = ftell(f);
        fseek(f, 0, SEEK_SET);
        char *b = sz > 0 && sz < (256 << 20) ? malloc((size_t)sz) : NULL;
        if (b && fread(b, 1, (size_t)sz, f) == (size_t)sz) { fclose(f); lua_pushlstring(L, b, (size_t)sz); free(b); return 1; }
        fclose(f); free(b);
    }
    int n = ((int (__cdecl *)(const char *))VA_STORAGE_SIZE)(path);
    if (n <= 0 || n > (256 << 20)) { lua_pushnil(L); lua_pushliteral(L, "not in the game's files"); return 2; }
    char *b = malloc((size_t)n + 64);
    if (!b) { lua_pushnil(L); lua_pushliteral(L, "out of memory"); return 2; }
    int got = ((int (__cdecl *)(const char *, void *))VA_STORAGE)(path, b);
    if (got <= 0) { free(b); lua_pushnil(L); lua_pushliteral(L, "read failed"); return 2; }
    lua_pushlstring(L, b, (size_t)(got < n ? got : n));
    free(b);
    return 1;
}
// mod.assets.list([glob]) → {path…}: the resident textures' paths (UI / sprite loads and mesh textures), sorted
static int glob_match(const char *g, const char *s);
static int cmpstr(const void *a, const void *b) { return strcmp(*(const char *const *)a, *(const char *const *)b); }
static int l_list(lua_State *L) {
    char g[128] = "*";
    if (!lua_isnoneornil(L, 1)) norm(g, luaL_checkstring(L, 1), sizeof g);
    const char **v = malloc(sizeof *v * NMAP);
    int n = 0;
    EnterCriticalSection(&g_cs);
    for (unsigned i = 0; i < NMAP && v; i++)
        if (g_map[i].tex && g_map[i].path[0] && glob_match(g, g_map[i].path)) {
            int dup = 0;
            for (int k = 0; k < n; k++) if (!strcmp(v[k], g_map[i].path)) { dup = 1; break; }
            if (!dup) v[n++] = g_map[i].path;
        }
    if (v) qsort(v, (size_t)n, sizeof *v, cmpstr);
    lua_createtable(L, n, 0);
    for (int k = 0; k < n; k++) { lua_pushstring(L, v[k]); lua_rawseti(L, -2, k + 1); }
    LeaveCriticalSection(&g_cs);
    free(v);
    return 1;
}
// mod.assets.hd(dir | nil) — HD pictures from dir (files <dir><game path>.png, e.g. bmp/ivent/bg_hiro1.bmp.png) for
// loads from now on (resident pictures: mod.assets.reload); nil = off.  mod.assets.hd_stats() → {dir, hits, misses}
static int l_hd(lua_State *L) {
    const char *d = luaL_optstring(L, 1, NULL);
    if (!d) g_hd_dir[0] = 0;
    else {
        size_t n = strlen(d);
        if (n + 2 >= sizeof g_hd_dir) return luaL_error(L, "hd: path too long");
        memcpy(g_hd_dir, d, n + 1);
        if (n && d[n - 1] != '\\' && d[n - 1] != '/') { g_hd_dir[n] = '\\'; g_hd_dir[n + 1] = 0; }
    }
    widebg_flush();   // wide-background strips have HD versions in the pack (rml-hd --widen)
    lua_pushboolean(L, 1);
    return 1;
}
static int l_hd_stats(lua_State *L) {
    lua_newtable(L);
    lua_pushstring(L, g_hd_dir);           lua_setfield(L, -2, "dir");
    lua_pushinteger(L, (lua_Integer)g_hd_hits); lua_setfield(L, -2, "hits");
    lua_pushinteger(L, (lua_Integer)g_hd_miss); lua_setfield(L, -2, "misses");
    return 1;
}
// mod.assets.replaced() → {path = {bytes, w, h, hits}}
static int l_replaced(lua_State *L) {
    lua_newtable(L);
    EnterCriticalSection(&g_cs);
    for (unsigned i = 0; i < NREPL; i++) {
        if (!g_repl[i].bytes) continue;
        lua_newtable(L);
        lua_pushinteger(L, (lua_Integer)g_repl[i].n); lua_setfield(L, -2, "bytes");
        lua_pushinteger(L, g_repl[i].w);              lua_setfield(L, -2, "w");
        lua_pushinteger(L, g_repl[i].h);              lua_setfield(L, -2, "h");
        lua_pushinteger(L, g_repl[i].hits);           lua_setfield(L, -2, "hits");
        lua_setfield(L, -2, g_repl[i].path);
    }
    LeaveCriticalSection(&g_cs);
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
    lua_pushcfunction(L, l_replace);     lua_setfield(L, -2, "replace");
    lua_pushcfunction(L, l_hd);          lua_setfield(L, -2, "hd");
    lua_pushcfunction(L, l_hd_stats);    lua_setfield(L, -2, "hd_stats");
    lua_pushcfunction(L, l_replaced);    lua_setfield(L, -2, "replaced");
    lua_pushcfunction(L, l_extract);     lua_setfield(L, -2, "extract");
    lua_pushcfunction(L, l_list);        lua_setfield(L, -2, "list");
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
    if (MH_CreateHook((void *)VA_LOAD_MESH, (void *)mesh_detour, (void **)&g_mesh_orig) != MH_OK ||
        MH_EnableHook((void *)VA_LOAD_MESH) != MH_OK) {
        ml_log("[assets] hook on the mesh texture loader 0x%08x failed: mesh textures not replaceable", VA_LOAD_MESH);
        g_mesh_orig = NULL;
    }
    ml_log("[assets] UI texture loader 0x%08x hooked (texture -> path, transforms%s)", VA_LOAD_UI,
           g_d3dx_orig ? "" : " OFF");
}
