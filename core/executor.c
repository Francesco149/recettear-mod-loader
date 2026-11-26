// core/executor.c — the main-thread executor.  See executor.h.
// Forked from sotes-mod-loader (core/UPSTREAM.md): the queue / on_frame / deferred-init parts are
// unchanged; the bootstrap (window subclass + flip hook) is replaced by a tick hook armed at bring-up.

#include "executor.h"
#include "mem.h"
#include "lua_host.h"
#include "config.h"
#include "native_bridge.h"
#include "loader_internal.h"

#include <windows.h>
#include <string.h>

#include "lua.h"
#include "lauxlib.h"
#include "MinHook.h"

static lua_State *g_L;
static int g_armed;
static uint32_t g_main_tid;   // engine thread id (set at bring-up)

uint32_t exec_main_tid(void) { return g_main_tid; }
uint32_t *exec_main_tid_ptr(void) { return &g_main_tid; }   // hooks.c bakes this addr into the typed-hook gate

// ── the frame hook ───────────────────────────────────────────────────────────
// The render function 0x4547ab (ENGINE-MAP "Main loop"): one call per rendered frame, from its only
// caller, the loop tick 0x47be92, after the frame's sim steps and before EndScene/Present.  (Not the
// tick itself: it busy-polls in the last ~3 ms of each frame budget, ~40k calls/s.)  Observer only:
// pushal → drain → popal → tail-jump to the trampoline (stack intact; the fn is __usercall).
#define TICK_VA 0x4547abu
static const unsigned char TICK_BYTES[] = { 0x51, 0x56, 0x57, 0xe8, 0xf3, 0x86, 0xfb, 0xff, 0x84, 0xc0, 0x0f, 0x85 };

void  tick_c(void)       asm("rml_tick_c");
void *g_tick_orig        asm("rml_tick_orig");
static volatile uint32_t g_frames;

__asm__(
    ".text\n"
    ".globl rml_tick_detour\n"
    "rml_tick_detour:\n"
    "  pushal\n"
    "  pushfl\n"
    "  call rml_tick_c\n"
    "  popfl\n"
    "  popal\n"
    "  jmp *rml_tick_orig\n"
);
extern void rml_tick_detour(void) asm("rml_tick_detour");

void tick_c(void) {
    g_frames++;
    exec_on_safepoint();
}
uint32_t exec_frame(void) { return g_frames; }
int      exec_armed(void) { return g_armed; }

// ── deferred mod inits (run on the main thread at the first safepoint) ───────
#define MAX_DEFER 64
static struct { char name[64], dir[MAX_PATH], path[MAX_PATH]; } g_defer[MAX_DEFER];
static int g_ndefer, g_inited;
// native mods: RmlModInit is deferred here too, so it runs on the engine thread (like Lua init).
#define MAX_NDEFER 64
static struct { char name[64]; RmlModInitFn init; } g_ndef[MAX_NDEFER];
static int g_nndef;

void exec_defer_mod(const char *name, const char *dir, const char *init_path) {
    if (g_ndefer >= MAX_DEFER) { ml_log("[exec] defer list full — dropping %s", name); return; }
    _snprintf(g_defer[g_ndefer].name, 64, "%s", name);
    _snprintf(g_defer[g_ndefer].dir, MAX_PATH, "%s", dir);
    _snprintf(g_defer[g_ndefer].path, MAX_PATH, "%s", init_path);
    g_ndefer++;
}
void exec_defer_native(const char *name, RmlModInitFn init) {
    if (g_nndef >= MAX_NDEFER) { ml_log("[exec] native defer full — dropping %s", name); return; }
    _snprintf(g_ndef[g_nndef].name, 64, "%s", name);
    g_ndef[g_nndef].init = init;
    g_nndef++;
}
// One-shot C callbacks run on the ENGINE thread at the first safepoint (like a native mod init but
// no ABI) — for game-specific setup that must install hooks / register on_frame on the engine
// thread without racing the loader thread (e.g. the SotES save auto-load harness).
#define MAX_DEFERFN 8
static void (*g_deferfn[MAX_DEFERFN])(void);
static int g_ndeferfn;
void exec_defer_fn(void (*fn)(void)) {
    if (fn && g_ndeferfn < MAX_DEFERFN) g_deferfn[g_ndeferfn++] = fn;
    else if (fn) ml_log("[exec] defer-fn list full");
}
static void run_deferred(void) {
    // Native mods first (typically infrastructure), then Lua mods — both on the engine thread.
    for (int i = 0; i < g_nndef; i++) {
        int rc = g_ndef[i].init(rml_api());
        ml_log("[exec] native mod init: %s -> %d", g_ndef[i].name, rc);
    }
    for (int i = 0; i < g_ndefer; i++) lh_run_mod(g_defer[i].name, g_defer[i].dir, g_defer[i].path);
    for (int i = 0; i < g_ndeferfn; i++) g_deferfn[i]();
}
void exec_run_deferred_inline(void) { run_deferred(); }   // fallback (loader thread)

// ── job queue (mod.main) + on_frame list — each entry is a Lua ref OR a native C cb ──
typedef struct { int is_c; int ref; RmlJobFn cfn; void *user; } exec_cb;
#define MAX_JOBS 256
static exec_cb g_job[MAX_JOBS]; static int g_job_head, g_job_tail;
static CRITICAL_SECTION g_lock;
static int g_lock_init;

#define MAX_ONFRAME 128
static exec_cb g_onframe[MAX_ONFRAME]; static int g_nonframe;

static void run_ref_once(int ref) {   // rawgeti -> pcall -> unref (main thread)
    lua_rawgeti(g_L, LUA_REGISTRYINDEX, ref);
    if (lua_pcall(g_L, 0, 0, 0) != 0) { ml_log("[exec] main job error: %s", lua_tostring(g_L, -1)); lua_pop(g_L, 1); }
    luaL_unref(g_L, LUA_REGISTRYINDEX, ref);
}
static void job_push(exec_cb j) {
    EnterCriticalSection(&g_lock);
    g_job[g_job_tail] = j;
    g_job_tail = (g_job_tail + 1) % MAX_JOBS;
    if (g_job_tail == g_job_head) g_job_head = (g_job_head + 1) % MAX_JOBS;   // full: drop oldest
    LeaveCriticalSection(&g_lock);
}
static void drain_jobs(void) {
    for (;;) {
        exec_cb j; int have = 0;
        EnterCriticalSection(&g_lock);
        if (g_job_head != g_job_tail) { j = g_job[g_job_head]; g_job_head = (g_job_head + 1) % MAX_JOBS; have = 1; }
        LeaveCriticalSection(&g_lock);
        if (!have) break;
        if (j.is_c) { if (j.cfn) j.cfn(j.user); } else run_ref_once(j.ref);   // outside the lock: may enqueue more
    }
}
static void run_onframe(void) {
    for (int i = 0; i < g_nonframe; ) {
        exec_cb *c = &g_onframe[i];
        if (c->is_c) { if (c->cfn) c->cfn(c->user); i++; continue; }   // native cb (not pcall-isolated — see note)
        lua_rawgeti(g_L, LUA_REGISTRYINDEX, c->ref);
        if (lua_pcall(g_L, 0, 0, 0) != 0) {   // a faulting Lua callback is DISABLED, not propagated (invariant #7)
            ml_log("[exec] on_frame error (disabling cb): %s", lua_tostring(g_L, -1));
            lua_pop(g_L, 1);
            luaL_unref(g_L, LUA_REGISTRYINDEX, c->ref);
            g_onframe[i] = g_onframe[--g_nonframe];
        } else i++;
    }
}

// MAIN THREAD, every tick (via the tick hook, or a test harness).
void exec_on_safepoint(void) {
    static volatile long in_sp;
    if (InterlockedExchange(&in_sp, 1)) return;   // reentrancy guard
    if (!g_main_tid) g_main_tid = GetCurrentThreadId();
    if (!g_inited) { g_inited = 1; run_deferred(); }   // mods init here — on the main thread
    drain_jobs();
    run_onframe();
    config_mod_flush(0);   // debounced: persist mod-config changes once a burst settles
    InterlockedExchange(&in_sp, 0);
}

// ── Lua: mod.main / mod.on_frame ─────────────────────────────────────────────
static int l_main(lua_State *L) {
    if (!lua_isfunction(L, 1)) return 0;
    lua_pushvalue(L, 1);
    int ref = luaL_ref(L, LUA_REGISTRYINDEX);
    if (!g_armed) { run_ref_once(ref); return 0; }   // no executor: run now (already a safe thread)
    exec_cb j = { 0, ref, NULL, NULL };
    job_push(j);
    return 0;
}
static int l_on_frame(lua_State *L) {
    if (!lua_isfunction(L, 1)) return 0;
    lua_pushvalue(L, 1);
    int ref = luaL_ref(L, LUA_REGISTRYINDEX);
    if (g_nonframe < MAX_ONFRAME) { exec_cb c = { 0, ref, NULL, NULL }; g_onframe[g_nonframe++] = c; }
    else { luaL_unref(L, LUA_REGISTRYINDEX, ref); ml_log("[exec] on_frame list full"); }
    return 0;
}

// ── native-mod C callbacks (the ABI bridge's main_enqueue / on_frame) ─────────
void exec_enqueue_c(RmlJobFn fn, void *user) {
    if (!fn) return;
    if (!g_armed) { fn(user); return; }               // no executor yet: run now (caller is a safe thread)
    exec_cb j = { 1, 0, fn, user };
    job_push(j);                                       // thread-safe (locked): a worker may enqueue engine work
}
void exec_on_frame_c(RmlJobFn fn, void *user) {
    if (!fn) return;                                   // register on the main thread (the list is unlocked, like Lua's)
    if (g_nonframe < MAX_ONFRAME) { exec_cb c = { 1, 0, fn, user }; g_onframe[g_nonframe++] = c; }
    else ml_log("[exec] on_frame list full (native)");
}

void exec_init(lua_State *L) {
    g_L = L;
    if (!g_lock_init) { InitializeCriticalSection(&g_lock); g_lock_init = 1; }
}
void exec_push_main(lua_State *L)     { lua_pushcfunction(L, l_main); }
void exec_push_on_frame(lua_State *L) { lua_pushcfunction(L, l_on_frame); }

// ── bring-up: verify the tick's code bytes, hook it ──────────────────────────
int exec_bringup(void) {
    g_main_tid = GetCurrentThreadId();   // bring-up runs inside the game's Direct3DCreate8: the main thread
    const void *va = (const void *)(uintptr_t)TICK_VA;
    if (!mem_readable(va, sizeof TICK_BYTES) || memcmp(va, TICK_BYTES, sizeof TICK_BYTES) != 0) {
        ml_log("[exec] tick 0x%08x: code bytes differ — executor NOT armed (frame hook)", TICK_VA);
        return 0;
    }
    MH_STATUS s = MH_Initialize();
    if (s != MH_OK && s != MH_ERROR_ALREADY_INITIALIZED) { ml_log("[exec] MH_Initialize failed (%d)", s); return 0; }
    s = MH_CreateHook((LPVOID)va, (LPVOID)&rml_tick_detour, &g_tick_orig);
    if (s != MH_OK) { ml_log("[exec] MH_CreateHook(tick) failed (%d)", s); return 0; }
    if (MH_EnableHook((LPVOID)va) != MH_OK) { ml_log("[exec] MH_EnableHook(tick) failed"); return 0; }
    g_armed = 1;
    ml_log("[exec] frame hook armed @ 0x%08x (main thread %lu)", TICK_VA, (unsigned long)g_main_tid);
    return 1;
}
