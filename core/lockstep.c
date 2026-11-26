// core/lockstep.c — deterministic retail on the real exe.  See lockstep.h.
#include "lockstep.h"
#include "callsite.h"
#include "config.h"
#include "input.h"
#include "mem.h"
#include "loader_internal.h"

#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "lua.h"
#include "lauxlib.h"

#define VA_CLOCK     0x47be2fu
#define DAT_RNG      0x6023a0u
#define DAT_TICKGATE 0x73dfca0u
#define DAT_SCENE    0x438b1c0u
#define RT_DATA_LO   0x528000u
#define RT_DATA_HI   (0x964f000u + 0x8e0u)

static int      g_on, g_turbo, g_has_seed, g_ended;
static uint32_t g_seed = 19937, g_frame, g_vclock, g_hash_every, g_end_at;
static uint32_t g_dump_at[16]; static int g_ndump;
static LARGE_INTEGER g_qf, g_t0;
static char     g_rundir_dump[MAX_PATH];

int      ls_active(void) { return g_on; }
uint32_t ls_frame(void)  { return g_frame; }

// ── IAT patch (the exe's own imports only; our DLL and system DLLs keep the real functions) ──
static void *iat_patch(const char *name, void *fn) {
    uint8_t *base = (uint8_t *)GetModuleHandleA(NULL);
    IMAGE_NT_HEADERS32 *nt = (IMAGE_NT_HEADERS32 *)(base + ((IMAGE_DOS_HEADER *)base)->e_lfanew);
    IMAGE_DATA_DIRECTORY dd = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
    if (!dd.VirtualAddress) return NULL;
    for (IMAGE_IMPORT_DESCRIPTOR *d = (IMAGE_IMPORT_DESCRIPTOR *)(base + dd.VirtualAddress); d->Name; d++) {
        if (!d->OriginalFirstThunk) continue;
        IMAGE_THUNK_DATA32 *names = (IMAGE_THUNK_DATA32 *)(base + d->OriginalFirstThunk);
        IMAGE_THUNK_DATA32 *iat   = (IMAGE_THUNK_DATA32 *)(base + d->FirstThunk);
        for (; names->u1.AddressOfData; names++, iat++) {
            if (names->u1.Ordinal & IMAGE_ORDINAL_FLAG32) continue;
            IMAGE_IMPORT_BY_NAME *ibn = (IMAGE_IMPORT_BY_NAME *)(base + names->u1.AddressOfData);
            if (strcmp((const char *)ibn->Name, name)) continue;
            void *orig = (void *)(uintptr_t)iat->u1.Function;
            DWORD old;
            VirtualProtect(&iat->u1.Function, 4, PAGE_READWRITE, &old);
            iat->u1.Function = (DWORD)(uintptr_t)fn;
            VirtualProtect(&iat->u1.Function, 4, old, &old);
            return orig;
        }
    }
    return NULL;
}

// ── virtual time ─────────────────────────────────────────────────────────────
static DWORD v_ms(void) { return 1000000u + g_frame * 17u; }
static DWORD WINAPI my_timeGetTime(void) { return v_ms(); }
static DWORD WINAPI my_GetTickCount(void) { return v_ms(); }
static BOOL  WINAPI my_QPC(LARGE_INTEGER *p) { p->QuadPart = (LONGLONG)v_ms() * 1000; return TRUE; }
static BOOL  WINAPI my_QPF(LARGE_INTEGER *p) { p->QuadPart = 1000000; return TRUE; }
static void  WINAPI my_GetLocalTime(SYSTEMTIME *t) {
    memset(t, 0, sizeof *t); t->wYear = 2010; t->wMonth = 1; t->wDay = 1; t->wHour = 12;
    t->wSecond = (WORD)((v_ms() / 1000) % 60); t->wMinute = (WORD)((v_ms() / 60000) % 60);
}
static void  WINAPI my_GetSystemTime(SYSTEMTIME *t) { my_GetLocalTime(t); }
static DWORD WINAPI my_GetTimeZoneInformation(TIME_ZONE_INFORMATION *z) { memset(z, 0, sizeof *z); return TIME_ZONE_ID_UNKNOWN; }

// ── deferred loader workers ──────────────────────────────────────────────────
static struct { HANDLE h; uint32_t fn, frame; } g_def[32]; static int g_ndef;
static long g_threads;
typedef HANDLE (WINAPI *create_thread_t)(LPSECURITY_ATTRIBUTES, SIZE_T, LPTHREAD_START_ROUTINE, LPVOID, DWORD, LPDWORD);
static create_thread_t real_CreateThread;
static HANDLE WINAPI my_CreateThread(LPSECURITY_ATTRIBUTES sa, SIZE_T st, LPTHREAD_START_ROUTINE fn, LPVOID arg, DWORD fl, LPDWORD tid) {
    long n = InterlockedIncrement(&g_threads);
    if (g_ndef >= 32) { ml_log("[lockstep] >32 pending workers — running f%u's undeferred", g_frame); return real_CreateThread(sa, st, fn, arg, fl, tid); }
    DWORD real_tid;
    HANDLE h = real_CreateThread(sa, st, fn, arg, fl | CREATE_SUSPENDED, &real_tid);
    if (!h) return h;
    if (tid) *tid = 0x1000 + (DWORD)n;     // deterministic id seen by the game
    HANDLE dup;
    DuplicateHandle(GetCurrentProcess(), h, GetCurrentProcess(), &dup, 0, FALSE, DUPLICATE_SAME_ACCESS);
    g_def[g_ndef].h = dup; g_def[g_ndef].fn = (uint32_t)(uintptr_t)fn; g_def[g_ndef].frame = g_frame; g_ndef++;
    return h;
}
static void run_deferred(void) {
    for (int i = 0; i < g_ndef; i++) {
        ResumeThread(g_def[i].h);
        DWORD r = WaitForSingleObject(g_def[i].h, 120000);
        if (r != WAIT_OBJECT_0) ml_log("[lockstep] worker %08x (f%u) did not finish (wait=%lu)", g_def[i].fn, g_def[i].frame, r);
        CloseHandle(g_def[i].h);
    }
    g_ndef = 0;
}

// ── state hash / dumps ───────────────────────────────────────────────────────
static uint32_t *g_vol; static int g_nvol;
static int cmp_u32(const void *a, const void *b) { uint32_t x = *(const uint32_t *)a, y = *(const uint32_t *)b; return x < y ? -1 : x > y; }
static void load_volatile(const char *path) {
    FILE *f = fopen(path, "r");
    if (!f) { ml_log("[lockstep] volatile %s: not found", path); return; }
    int cap = 1024; g_vol = (uint32_t *)malloc(cap * 4);
    char line[128];
    while (fgets(line, sizeof line, f)) {
        if (line[0] == '#' || line[0] == '\n') continue;
        if (g_nvol == cap) { cap *= 2; g_vol = (uint32_t *)realloc(g_vol, cap * 4); }
        g_vol[g_nvol++] = (uint32_t)strtoul(line, NULL, 16) & ~3u;
    }
    fclose(f);
    qsort(g_vol, g_nvol, 4, cmp_u32);
    ml_log("[lockstep] volatile: %d address(es) masked", g_nvol);
}
uint64_t ls_state_hash(void) {
    uint64_t h = 1469598103934665603ull;
    int vi = 0;
    for (uint32_t a = RT_DATA_LO; a < (RT_DATA_HI & ~3u); a += 4) {
        uint32_t v = *(const uint32_t *)(uintptr_t)a;
        while (vi < g_nvol && g_vol[vi] < a) vi++;
        if (vi < g_nvol && g_vol[vi] == a) v = 0x9e3779b9u;
        h ^= v; h *= 1099511628211ull;
    }
    return h;
}
// pages (1 bit / 4 KB of the 4 GB space) of every mapping that is not the exe image: a dword diff whose two
// values both point into such pages is a pointer (heap / COM / DLL), not game state (rml det classifies)
static uint8_t g_ext[1u << 17];
static void build_ext_map(void) {
    memset(g_ext, 0, sizeof g_ext);
    uint32_t a = 0x10000, img_lo = 0x400000, img_hi = 0x400000 + 0x9555000;
    for (;;) {
        MEMORY_BASIC_INFORMATION mi;
        if (!VirtualQuery((void *)(uintptr_t)a, &mi, sizeof mi)) break;
        uint32_t lo = (uint32_t)(uintptr_t)mi.BaseAddress, sz = (uint32_t)mi.RegionSize, hi = lo + sz;
        if (mi.State != MEM_FREE && !(lo >= img_lo && lo < img_hi))
            for (uint32_t p = lo >> 12; p < (hi ? hi >> 12 : 0x100000u); p++) g_ext[p >> 3] |= (uint8_t)(1u << (p & 7));
        if (!hi || hi <= a) break;
        a = hi;
    }
}
// "RMLD" u32 version(2) u32 frame u32 lo u32 hi, u32 npages, then {u32 va, 4096 bytes} per non-zero page,
// then the 128 KB ext-page bitmap
static int dump_state(const char *path) {
    FILE *f = fopen(path, "wb");
    if (!f) { ml_log("[lockstep] cannot write %s", path); return 0; }
    uint32_t hdr[6] = { 0x444c4d52u, 2, g_frame, RT_DATA_LO, RT_DATA_HI, 0 };
    fwrite(hdr, sizeof hdr, 1, f);
    static uint8_t zero[4096];
    unsigned pages = 0;
    for (uint32_t a = RT_DATA_LO; a < RT_DATA_HI; a += 4096) {
        uint32_t n = RT_DATA_HI - a < 4096 ? RT_DATA_HI - a : 4096;
        uint8_t pg[4096] = { 0 };
        memcpy(pg, (const void *)(uintptr_t)a, n);
        if (!memcmp(pg, zero, 4096)) continue;
        fwrite(&a, 4, 1, f); fwrite(pg, 4096, 1, f); pages++;
    }
    build_ext_map();
    fwrite(g_ext, sizeof g_ext, 1, f);
    fseek(f, 20, SEEK_SET); fwrite(&pages, 4, 1, f);
    fclose(f);
    ml_log("[lockstep] dump f%u -> %s (%u pages)", g_frame, path, pages);
    return 1;
}

// ── movie (openrecet flat trace) ─────────────────────────────────────────────
typedef struct { uint32_t frame, kind, value; } mev;   // kind 0 buttons, 1 esc, 2 rngseed
static mev *g_mv; static int g_nmv, g_imv;
static uint16_t g_sticky;
static int g_replay;
static FILE *g_rec; static uint16_t g_rec_last = 0xffff;

static const char *num_after(const char *s, const char *key) {
    const char *p = strstr(s, key);
    if (!p) return NULL;
    p += strlen(key);
    while (*p == ' ' || *p == ':' || *p == '"' || *p == '[') p++;
    return p;
}
static int load_movie(const char *path) {
    FILE *f = fopen(path, "r");
    if (!f) { ml_log("[lockstep] movie %s: not found", path); return 0; }
    int cap = 4096; g_mv = (mev *)malloc(cap * sizeof *g_mv);
    char line[512];
    int bad = 0;
    while (fgets(line, sizeof line, f)) {
        if (line[0] != '{') continue;
        mev e = { 0, 0, 0 };
        const char *p;
        if ((p = num_after(line, "\"frame\"")) && strstr(line, "\"buttons\"")) {
            e.frame = strtoul(p, NULL, 10); e.kind = 0;
            const char *b = num_after(line, "\"buttons\"");
            e.value = strtoul(b, NULL, 0);
        } else if ((p = num_after(line, "\"esc\""))) {
            e.frame = strtoul(p, NULL, 10); e.kind = 1;
        } else if ((p = num_after(line, "\"rngseed\""))) {
            char *q; e.frame = strtoul(p, &q, 10);
            while (*q == ',' || *q == ' ') q++;
            e.value = strtoul(q, NULL, 0); e.kind = 2;
        } else {
            if (!strstr(line, "\"savefile\"")) { if (bad++ < 3) ml_log("[lockstep] movie: ignored line %.80s", line); }
            continue;
        }
        if (g_nmv == cap) { cap *= 2; g_mv = (mev *)realloc(g_mv, cap * sizeof *g_mv); }
        g_mv[g_nmv++] = e;
    }
    fclose(f);
    ml_log("[lockstep] movie %s: %d event(s), last frame %u", path, g_nmv, g_nmv ? g_mv[g_nmv - 1].frame : 0);
    return 1;
}

int ls_replay_mask(uint16_t *mask) {
    if (!g_on) return 0;
    *(volatile uint32_t *)DAT_TICKGATE = 1;     // never park in WaitMessage
    if (!g_replay) return 0;
    while (g_imv < g_nmv && g_mv[g_imv].frame <= g_frame) {
        mev *e = &g_mv[g_imv++];
        if (e->kind == 0) g_sticky = (uint16_t)e->value;
        else if (e->kind == 1 && e->frame == g_frame) {
            HWND h = (HWND)input_hwnd();
            if (h) { PostMessageA(h, WM_KEYDOWN, VK_ESCAPE, 0x00010001); PostMessageA(h, WM_KEYUP, VK_ESCAPE, 0xC0010001); }
        } else if (e->kind == 2 && e->frame == g_frame && e->frame) *(volatile uint32_t *)DAT_RNG = e->value;
    }
    *mask = g_sticky;
    return 1;
}
void ls_record_mask(uint16_t mask) {
    if (!g_rec || mask == g_rec_last) return;
    fprintf(g_rec, "{\"frame\": %u, \"buttons\": \"0x%04x\"}\n", g_frame, mask);
    fflush(g_rec);
    g_rec_last = mask;
}
void ls_note_esc(void) {
    if (g_rec && !g_replay) { fprintf(g_rec, "{\"esc\": %u}\n", g_frame); fflush(g_rec); }
}

// ── the boundary (clock call site, pre: replaces the clock) ─────────────────
static int is_dump(uint32_t f) { for (int i = 0; i < g_ndump; i++) if (g_dump_at[i] == f) return 1; return 0; }
static void boundary(void) {
    if (g_frame == 0 && g_has_seed) *(volatile uint32_t *)DAT_RNG = g_seed;
    g_vclock += 17;
    if (g_ndef) run_deferred();
    if (g_hash_every && g_frame && g_frame % g_hash_every == 0)
        ml_log("hash f%u sem=%016llx rng=%08x scene=%d", g_frame, (unsigned long long)ls_state_hash(),
               *(volatile uint32_t *)DAT_RNG, *(volatile int32_t *)DAT_SCENE);
    if (is_dump(g_frame)) {
        char p[MAX_PATH]; _snprintf(p, MAX_PATH, "%sstate_f%06u.rmld", g_rundir_dump, g_frame); p[MAX_PATH - 1] = 0;
        dump_state(p);
    }
    if (g_end_at && g_frame == g_end_at && !g_ended) {
        g_ended = 1;
        ml_log("RESULT frame=%u sem=%016llx rng=%08x scene=%d threads=%ld", g_frame, (unsigned long long)ls_state_hash(),
               *(volatile uint32_t *)DAT_RNG, *(volatile int32_t *)DAT_SCENE, g_threads);
        if (g_rec) { fclose(g_rec); g_rec = NULL; }
    }
    if (!g_turbo) {
        LARGE_INTEGER t; QueryPerformanceCounter(&t);
        double due = g_frame * (1000.0 / 60.0), now = (double)(t.QuadPart - g_t0.QuadPart) * 1000.0 / (double)g_qf.QuadPart;
        if (due > now + 1) Sleep((DWORD)(due - now));
    }
    g_frame++;
}
static int clock_pre(uint32_t *regs, void *u) {
    (void)u;
    boundary();
    regs[RML_R_EAX] = g_vclock;
    return 1;
}

int ls_bringup(void) {
    if (!config_get_bool("lockstep", 0)) return 0;
    uintptr_t site = cs_unique_site(VA_CLOCK);
    if (!site) { ml_log("[lockstep] clock call site not unique — lockstep OFF"); return 0; }
    const char *pace = config_get_str("pace", "realtime");
    g_turbo = !strcmp(pace, "turbo");
    const char *seed = config_get_str("seed", "19937");
    g_has_seed = strcmp(seed, "none") != 0;
    g_seed = (uint32_t)strtoul(seed, NULL, 0);
    g_hash_every = (uint32_t)config_get_int("hash_every", 0);
    g_end_at = (uint32_t)config_get_int("end_at", 0);
    const char *d = config_get_str("dump_at", "");
    for (const char *p = d; *p && g_ndump < 16; ) {
        g_dump_at[g_ndump++] = (uint32_t)strtoul(p, (char **)&p, 10);
        while (*p == ',' || *p == ' ') p++;
    }
    _snprintf(g_rundir_dump, MAX_PATH, "%s", g_gamedir);
    const char *vol = config_get_str("volatile", "");
    if (*vol) { char p[MAX_PATH]; _snprintf(p, MAX_PATH, "%s%s", (vol[1] == ':' ? "" : g_gamedir), vol); load_volatile(p); }
    const char *mv = config_get_str("movie", ""), *rec = config_get_str("record", "");
    if (*mv) { char p[MAX_PATH]; _snprintf(p, MAX_PATH, "%s%s", (mv[1] == ':' ? "" : g_gamedir), mv); g_replay = load_movie(p); }
    if (*rec && !g_replay) {
        char p[MAX_PATH]; _snprintf(p, MAX_PATH, "%s%s", (rec[1] == ':' ? "" : g_gamedir), rec);
        g_rec = fopen(p, "w");
        if (g_rec) {
            fprintf(g_rec, "# rml flat trace (recorded): frame-absolute from boot; replays under lockstep (rhost-compatible)\n");
            if (g_has_seed) fprintf(g_rec, "{\"rngseed\": [0, %u]}\n", g_seed);
        }
    }
    QueryPerformanceFrequency(&g_qf); QueryPerformanceCounter(&g_t0);
    real_CreateThread = (create_thread_t)iat_patch("CreateThread", (void *)my_CreateThread);
    int nt = 0;
    nt += iat_patch("timeGetTime", (void *)my_timeGetTime) != NULL;
    nt += iat_patch("GetTickCount", (void *)my_GetTickCount) != NULL;
    nt += iat_patch("QueryPerformanceCounter", (void *)my_QPC) != NULL;
    nt += iat_patch("QueryPerformanceFrequency", (void *)my_QPF) != NULL;
    nt += iat_patch("GetLocalTime", (void *)my_GetLocalTime) != NULL;
    nt += iat_patch("GetSystemTime", (void *)my_GetSystemTime) != NULL;
    nt += iat_patch("GetTimeZoneInformation", (void *)my_GetTimeZoneInformation) != NULL;
    if (!real_CreateThread) { ml_log("[lockstep] CreateThread import not found — lockstep OFF"); return 0; }
    if (!cs_add_c(site, clock_pre, NULL, NULL, -200)) return 0;
    g_on = 1;
    ml_log("[lockstep] ON: clock site 0x%08x, pace=%s, seed=%s, vtime imports=%d, movie=%s, record=%s, hash_every=%u, end_at=%u",
           (unsigned)site, g_turbo ? "turbo" : "realtime", g_has_seed ? seed : "none", nt, g_replay ? mv : "-",
           g_rec ? rec : "-", g_hash_every, g_end_at);
    return 1;
}

// ── Lua: mod.lockstep ────────────────────────────────────────────────────────
static int l_active(lua_State *L) { lua_pushboolean(L, g_on); return 1; }
static int l_frame(lua_State *L)  { lua_pushnumber(L, g_frame); return 1; }
static int l_hash(lua_State *L)   { char b[24]; _snprintf(b, sizeof b, "%016llx", (unsigned long long)ls_state_hash()); lua_pushstring(L, b); return 1; }
static int l_dump(lua_State *L)   { lua_pushboolean(L, dump_state(luaL_checkstring(L, 1))); return 1; }
void ls_install_lua(lua_State *L, int idx) {
    lua_newtable(L);
    lua_pushcfunction(L, l_active); lua_setfield(L, -2, "active");
    lua_pushcfunction(L, l_frame);  lua_setfield(L, -2, "frame");
    lua_pushcfunction(L, l_hash);   lua_setfield(L, -2, "hash");
    lua_pushcfunction(L, l_dump);   lua_setfield(L, -2, "dump");
    lua_setfield(L, idx, "lockstep");
}
