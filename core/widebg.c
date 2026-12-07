// core/widebg.c — wide pictures from side strips (S9).  See widebg.h.
#include <windows.h>
#include <ctype.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "widebg.h"
#include "loader_internal.h"

#include "lua.h"
#include "lauxlib.h"

#define VA_D3DX_MEM 0x4cd30eu   // D3DXCreateTextureFromFileInMemoryEx (retail's static d3dx8; PNG / TGA / BMP / DDS / JPG)
typedef HRESULT (WINAPI *d3dx_fn)(void *, const void *, UINT, UINT, UINT, UINT, DWORD, DWORD, DWORD, DWORD, DWORD,
                                  DWORD, void *, void *, void **);
typedef struct { UINT Width, Height, Depth, MipLevels; DWORD Format, ResourceType, ImageFileFormat; } img_info_t;

#define NSIDE 2
typedef struct {
    uint8_t *bytes; size_t n;    // the file (kept until the texture exists)
    void *tex;                    // IDirect3DTexture8 *
    float w, u1, v1;              // strip width in rect texels; the image's extent in the texture
    int failed;
} strip_t;
struct widebg {
    char path[88];
    int rect[4];
    strip_t s[NSIDE];
};
#define NWB 64
static widebg_t g_wb[NWB];
static int g_n;

static void norm(char *d, const char *s, size_t n) {
    size_t k = 0;
    for (; s && s[k] && k < n - 1; k++) d[k] = s[k] == '\\' ? '/' : (char)tolower((unsigned char)s[k]);
    d[k] = 0;
}
static uint8_t *slurp(const char *file, size_t *n) {
    FILE *f = fopen(file, "rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END);
    long sz = ftell(f);
    fseek(f, 0, SEEK_SET);
    uint8_t *b = sz > 0 && sz < (64 << 20) ? (uint8_t *)malloc((size_t)sz) : NULL;
    if (b && fread(b, 1, (size_t)sz, f) != (size_t)sz) { free(b); b = NULL; }
    fclose(f);
    if (b) *n = (size_t)sz;
    return b;
}
static void release(strip_t *s) {
    if (s->tex) { void **vt = *(void ***)s->tex; ((ULONG (WINAPI *)(void *))vt[2])(s->tex); }
    free(s->bytes);
    memset(s, 0, sizeof *s);
}
static widebg_t *find(const char *k) {
    for (int i = 0; i < NWB; i++) if (g_wb[i].path[0] && !strcmp(g_wb[i].path, k)) return &g_wb[i];
    return NULL;
}

int widebg_set(const char *path, const char *left, const char *right, const int rect[4], const char **err) {
    char k[88];
    norm(k, path, sizeof k);
    widebg_t *e = find(k);
    if (!left || !right) {
        if (e) { release(&e->s[0]); release(&e->s[1]); e->path[0] = 0; g_n--; }
        return 0;
    }
    size_t nl = 0, nr = 0;
    uint8_t *bl = slurp(left, &nl), *br = slurp(right, &nr);
    if (!bl || !br) { free(bl); free(br); *err = "cannot read a strip file"; return -1; }
    if (!e) {
        for (int i = 0; i < NWB && !e; i++) if (!g_wb[i].path[0]) e = &g_wb[i];
        if (!e) { free(bl); free(br); *err = "too many wide pictures"; return -1; }
        g_n++;
    } else { release(&e->s[0]); release(&e->s[1]); }
    snprintf(e->path, sizeof e->path, "%s", k);
    if (rect) memcpy(e->rect, rect, sizeof e->rect);
    else { e->rect[0] = 0; e->rect[1] = 0; e->rect[2] = 640; e->rect[3] = 480; }
    e->s[0].bytes = bl; e->s[0].n = nl;
    e->s[1].bytes = br; e->s[1].n = nr;
    return 0;
}

const widebg_t *widebg_find(const char *path) {
    if (!g_n || !path) return NULL;
    return find(path);
}
int widebg_count(void) { return g_n; }
void widebg_rect(const widebg_t *e, int rect[4]) { memcpy(rect, e->rect, sizeof e->rect); }

void *widebg_tex(const widebg_t *ce, int side, void *dev8, float *w, float *u1, float *v1) {
    widebg_t *e = (widebg_t *)ce;
    strip_t *s = &e->s[side & 1];
    if (!s->tex && !s->failed && s->bytes && dev8) {
        img_info_t info;
        memset(&info, 0, sizeof info);
        // retail's UI parameters (texture-loader.md): file size, 1 level, managed (survives a Reset), no colour key
        HRESULT hr = ((d3dx_fn)VA_D3DX_MEM)(dev8, s->bytes, (UINT)s->n, 0, 0, 1, 0, 0, 1 /* MANAGED */,
                                            0xFFFFFFFFu, 0xFFFFFFFFu, 0, &info, NULL, &s->tex);
        if (FAILED(hr) || !s->tex || !info.Width || !info.Height) {
            ml_log("[widebg] %s: the %s strip did not load (hr 0x%08lx)", e->path, side ? "right" : "left", (unsigned long)hr);
            s->failed = 1; s->tex = NULL;
        } else {
            DWORD d[8];   // D3DSURFACE_DESC (d3d8): Format, Type, Usage, Pool, Size, MultiSampleType, Width, Height
            void **vt = *(void ***)s->tex;
            if (((HRESULT (WINAPI *)(void *, UINT, DWORD *))vt[14])(s->tex, 0, d) == 0 && d[6] && d[7]) {
                s->u1 = (float)info.Width / (float)d[6];
                s->v1 = (float)info.Height / (float)d[7];
            } else { s->u1 = 1.0f; s->v1 = 1.0f; }
            s->w = (float)info.Width * (float)e->rect[3] / (float)info.Height;
            ml_log("[widebg] %s: %s strip %ux%u (= %.0f texels wide)", e->path, side ? "right" : "left",
                   info.Width, info.Height, (double)s->w);
            free(s->bytes); s->bytes = NULL; s->n = 0;
        }
    }
    if (!s->tex) return NULL;
    *w = s->w; *u1 = s->u1; *v1 = s->v1;
    return s->tex;
}

// ── Lua: mod.screen.widen(path, left, right[, {x, y, w, h}]) / mod.screen.widened() ──────────────────────────────
static int l_widen(lua_State *L) {
    const char *path = luaL_checkstring(L, 1);
    const char *left = luaL_optstring(L, 2, NULL), *right = luaL_optstring(L, 3, NULL);
    int rect[4] = { 0, 0, 640, 480 }, *rp = NULL;
    if (lua_istable(L, 4)) {
        const char *f[4] = { "x", "y", "w", "h" };
        for (int i = 0; i < 4; i++) {
            lua_getfield(L, 4, f[i]);
            if (lua_isnumber(L, -1)) rect[i] = (int)lua_tointeger(L, -1);
            lua_pop(L, 1);
        }
        rp = rect;
    }
    if (rect[2] <= 0 || rect[3] <= 0) return luaL_error(L, "widen: bad rect");
    const char *err = NULL;
    if (widebg_set(path, left, right, rp ? rp : rect, &err) != 0) { lua_pushnil(L); lua_pushstring(L, err); return 2; }
    lua_pushboolean(L, 1);
    return 1;
}
static int l_widened(lua_State *L) {
    lua_newtable(L);
    for (int i = 0; i < NWB; i++) {
        widebg_t *e = &g_wb[i];
        if (!e->path[0]) continue;
        lua_newtable(L);
        lua_pushboolean(L, e->s[0].tex && e->s[1].tex); lua_setfield(L, -2, "loaded");
        lua_pushboolean(L, e->s[0].failed || e->s[1].failed); lua_setfield(L, -2, "failed");
        lua_pushnumber(L, e->s[0].w); lua_setfield(L, -2, "left_w");
        lua_pushnumber(L, e->s[1].w); lua_setfield(L, -2, "right_w");
        lua_setfield(L, -2, e->path);
    }
    return 1;
}
void widebg_push_lua(lua_State *L) {
    lua_pushcfunction(L, l_widen);   lua_setfield(L, -2, "widen");
    lua_pushcfunction(L, l_widened); lua_setfield(L, -2, "widened");
}
