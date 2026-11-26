// core/assets.c — texture → path for the UI / sprite loader 0x47193c.  See assets.h.
#include <windows.h>
#include <stdint.h>
#include <string.h>
#include <ctype.h>

#include "assets.h"
#include "MinHook.h"
#include "loader_internal.h"

#define VA_LOAD_UI 0x47193cu   // void __cdecl (int colorkey, int *slot, const char *path, int w, int h)

typedef void (__cdecl *load_fn)(int, int *, const char *, int, int);
static load_fn g_orig;

#define NMAP 4096   // open addressing on the texture pointer; retail holds a few hundred UI textures at once
typedef struct { const void *tex; char path[88]; } entry_t;
static entry_t g_map[NMAP];
static CRITICAL_SECTION g_cs;
static unsigned g_count;

static unsigned slot_of(const void *p) { return (unsigned)(((uintptr_t)p >> 4) * 2654435761u) & (NMAP - 1); }

static void put(const void *tex, const char *path) {
    if (!tex || !path) return;
    EnterCriticalSection(&g_cs);
    unsigned i = slot_of(tex), n = 0;
    while (g_map[i].tex && g_map[i].tex != tex && n++ < NMAP) i = (i + 1) & (NMAP - 1);
    if (n < NMAP) {
        if (!g_map[i].tex) g_count++;
        g_map[i].tex = tex;
        size_t k = 0;
        for (; path[k] && k < sizeof g_map[i].path - 1; k++)
            g_map[i].path[k] = path[k] == '\\' ? '/' : (char)tolower((unsigned char)path[k]);
        g_map[i].path[k] = 0;
    }
    LeaveCriticalSection(&g_cs);
}

const char *assets_path(const void *tex) {
    if (!tex) return NULL;
    const char *r = NULL;
    EnterCriticalSection(&g_cs);
    unsigned i = slot_of(tex), n = 0;
    while (g_map[i].tex && n++ < NMAP) {
        if (g_map[i].tex == tex) { r = g_map[i].path; break; }
        i = (i + 1) & (NMAP - 1);
    }
    LeaveCriticalSection(&g_cs);
    return r;
}
unsigned assets_count(void) { return g_count; }

static void __cdecl load_detour(int key, int *slot, const char *path, int w, int h) {
    g_orig(key, slot, path, w, h);
    if (slot && slot[0]) put((const void *)(uintptr_t)slot[0], path);
}

void assets_install(void) {
    static int done;
    if (done) return;
    done = 1;
    InitializeCriticalSection(&g_cs);
    MH_STATUS s = MH_Initialize();
    if (s != MH_OK && s != MH_ERROR_ALREADY_INITIALIZED) { ml_log("[assets] MH_Initialize failed (%d)", s); return; }
    if (MH_CreateHook((void *)VA_LOAD_UI, (void *)load_detour, (void **)&g_orig) != MH_OK ||
        MH_EnableHook((void *)VA_LOAD_UI) != MH_OK) {
        ml_log("[assets] hook on the UI texture loader 0x%08x failed", VA_LOAD_UI);
        return;
    }
    ml_log("[assets] UI texture loader 0x%08x hooked (texture -> path)", VA_LOAD_UI);
}
