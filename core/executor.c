// core/executor.c — the main-thread executor.  See executor.h.
// Forked from sotes-mod-loader (core/UPSTREAM.md): the queue / on_frame / deferred-init parts are
// unchanged; the bootstrap (window subclass + flip hook) is replaced by a tick hook armed at bring-up.

#include "executor.h"
#include "bootui.h"
#include "interp.h"
#include "mem.h"
#include "lua_host.h"
#include "config.h"
#include "native_bridge.h"
#include "loader_internal.h"
#include "callsite.h"

#include <windows.h>
#include <string.h>

#include "lua.h"
#include "lauxlib.h"

static lua_State *g_L;
static int g_armed;
static uint32_t g_main_tid;   // engine thread id (set at bring-up)

uint32_t exec_main_tid(void) { return g_main_tid; }
uint32_t *exec_main_tid_ptr(void) { return &g_main_tid; }   // hooks.c bakes this addr into the typed-hook gate

// ── the engine hooks (call-site redirects, callsite.c) ──────────────────────
// render 0x4547ab: one call per rendered frame from its only caller, the loop tick 0x47be92, after the
// frame's sim steps and before EndScene/Present.  (Not the tick itself: it busy-polls in the last ~3 ms
// of each frame budget, ~40k calls/s.)  pre = the safepoint (jobs, mod init, on_frame) + on_render pre;
// post = on_render post.  sim_a 0x4536cb post = on_tick (once per game tick, ×(speed+1) per frame).
#define VA_RENDER 0x4547abu
#define VA_SIM_A  0x4536cbu
static volatile uint32_t g_frames, g_ticks;
uintptr_t g_site_render, g_site_sim_a;

static void run_list(int ev);
static int  g_inited_flag(void);
static int  render_pre(uint32_t *regs, void *u)  { (void)regs; (void)u; g_frames++; exec_on_safepoint(); interp_tick_mark(); return 0; }
static void render_post(uint32_t *regs, void *u) { (void)regs; (void)u; run_list(EXEC_EV_RENDER_POST); }
static void run_deferred_once(void);
// mods init before the FIRST game tick's logic (the title builds its rows in tick 1's sim)
static int  sim_a_pre(uint32_t *regs, void *u)   { (void)regs; (void)u; if (!g_inited_flag()) run_deferred_once(); return 0; }
static void sim_a_post(uint32_t *regs, void *u)  { (void)regs; (void)u; g_ticks++; if (g_inited_flag()) run_list(EXEC_EV_TICK); }

uint32_t exec_frame(void) { return g_frames; }
uint32_t exec_tick(void)  { return g_ticks; }
int      exec_armed(void) { return g_armed; }
void     exec_on_present(void) { if (g_armed && GetCurrentThreadId() == g_main_tid && g_inited_flag()) run_list(EXEC_EV_PRESENT); }

// ── deferred mod inits (run on the main thread at the first safepoint) ───────
#define MAX_DEFER 64
static struct { char name[64], dir[MAX_PATH], path[MAX_PATH]; } g_defer[MAX_DEFER];
static int g_ndefer, g_inited;
static int g_inited_flag(void) { return g_inited; }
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
    for (int i = 0; i < g_ndefer; i++) {
        bootui_status("Loading mods (%d of %d): %s", i + 1, g_ndefer, g_defer[i].name);
        lh_run_mod(g_defer[i].name, g_defer[i].dir, g_defer[i].path);
    }
    bootui_status("Loading the game\xe2\x80\xa6");
    for (int i = 0; i < g_ndeferfn; i++) g_deferfn[i]();
}
void exec_run_deferred_inline(void) { run_deferred(); }   // fallback (loader thread)
void exec_device_created(void) { if (g_armed) run_deferred_once(); }   // CreateDevice (main thread): mods init before any scene
static void run_deferred_once(void) { if (!g_inited) { g_inited = 1; if (!g_main_tid) g_main_tid = GetCurrentThreadId(); run_deferred(); } }

// ── job queue (mod.main) + on_frame list — each entry is a Lua ref OR a native C cb ──
typedef struct { int is_c; int ref; RmlJobFn cfn; void *user; } exec_cb;
#define MAX_JOBS 256
static exec_cb g_job[MAX_JOBS]; static int g_job_head, g_job_tail;
static CRITICAL_SECTION g_lock;
static int g_lock_init;

#define MAX_ONFRAME 128
static exec_cb g_list[EXEC_EV_N][MAX_ONFRAME]; static int g_nlist[EXEC_EV_N];
static const char *const EV_NAME[EXEC_EV_N] = { "on_frame", "on_render(pre)", "on_render(post)", "on_tick", "on_present" };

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
static void run_list(int ev) {
    exec_cb *l = g_list[ev];
    for (int i = 0; i < g_nlist[ev]; ) {
        exec_cb *c = &l[i];
        if (c->is_c) { if (c->cfn) c->cfn(c->user); i++; continue; }   // native cb (not pcall-isolated — see note)
        lua_rawgeti(g_L, LUA_REGISTRYINDEX, c->ref);
        if (lua_pcall(g_L, 0, 0, 0) != 0) {   // a faulting Lua callback is DISABLED, not propagated (invariant #7)
            ml_log("[exec] %s error (disabling cb): %s", EV_NAME[ev], lua_tostring(g_L, -1));
            lua_pop(g_L, 1);
            luaL_unref(g_L, LUA_REGISTRYINDEX, c->ref);
            memmove(&l[i], &l[i + 1], (size_t)(g_nlist[ev] - i - 1) * sizeof *l);   // keep registration order
            g_nlist[ev]--;
        } else i++;
    }
}
static void list_add(int ev, exec_cb c) {
    if (g_nlist[ev] < MAX_ONFRAME) g_list[ev][g_nlist[ev]++] = c;
    else { if (!c.is_c) luaL_unref(g_L, LUA_REGISTRYINDEX, c.ref); ml_log("[exec] %s list full", EV_NAME[ev]); }
}

// MAIN THREAD, every tick (via the tick hook, or a test harness).
void exec_on_safepoint(void) {
    static volatile long in_sp;
    if (InterlockedExchange(&in_sp, 1)) return;   // reentrancy guard
    if (!g_main_tid) g_main_tid = GetCurrentThreadId();
    if (!g_inited) run_deferred_once();   // mods init here — on the main thread (normally sim_a pre got there first)
    drain_jobs();
    run_list(EXEC_EV_FRAME);
    run_list(EXEC_EV_RENDER_PRE);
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
static int l_on_ev(lua_State *L) {   // upvalue 1 = the event
    int ev = (int)lua_tointeger(L, lua_upvalueindex(1));
    if (!lua_isfunction(L, 1)) return 0;
    lua_pushvalue(L, 1);
    exec_cb c = { 0, luaL_ref(L, LUA_REGISTRYINDEX), NULL, NULL };
    list_add(ev, c);
    return 0;
}
static int l_on_render(lua_State *L) {   // mod.on_render(pre, post) — either may be nil
    if (lua_isfunction(L, 1)) { lua_pushvalue(L, 1); exec_cb c = { 0, luaL_ref(L, LUA_REGISTRYINDEX), NULL, NULL }; list_add(EXEC_EV_RENDER_PRE, c); }
    if (lua_isfunction(L, 2)) { lua_pushvalue(L, 2); exec_cb c = { 0, luaL_ref(L, LUA_REGISTRYINDEX), NULL, NULL }; list_add(EXEC_EV_RENDER_POST, c); }
    return 0;
}

// ── native-mod C callbacks (the ABI bridge's main_enqueue / on_frame) ─────────
void exec_enqueue_c(RmlJobFn fn, void *user) {
    if (!fn) return;
    if (!g_armed) { fn(user); return; }               // no executor yet: run now (caller is a safe thread)
    exec_cb j = { 1, 0, fn, user };
    job_push(j);                                       // thread-safe (locked): a worker may enqueue engine work
}
void exec_on_frame_c(RmlJobFn fn, void *user) { exec_on_ev_c(EXEC_EV_FRAME, fn, user); }
void exec_on_ev_c(int ev, RmlJobFn fn, void *user) {
    if (!fn || ev < 0 || ev >= EXEC_EV_N) return;      // register on the main thread (the lists are unlocked, like Lua's)
    exec_cb c = { 1, 0, fn, user };
    list_add(ev, c);
}

void exec_init(lua_State *L) {
    g_L = L;
    if (!g_lock_init) { InitializeCriticalSection(&g_lock); g_lock_init = 1; }
}
void exec_push_main(lua_State *L)     { lua_pushcfunction(L, l_main); }
void exec_push_on_ev(lua_State *L, int ev) { lua_pushinteger(L, ev); lua_pushcclosure(L, l_on_ev, 1); }
void exec_push_on_frame(lua_State *L) { exec_push_on_ev(L, EXEC_EV_FRAME); }
void exec_push_on_render(lua_State *L) { lua_pushcfunction(L, l_on_render); }

// ── bring-up: find the single call sites, redirect them ──────────────────────
int exec_bringup(void) {
    g_main_tid = GetCurrentThreadId();   // bring-up runs inside the game's Direct3DCreate8: the main thread
    g_site_render = cs_unique_site(VA_RENDER);
    g_site_sim_a  = cs_unique_site(VA_SIM_A);
    if (!g_site_render || !g_site_sim_a) {
        ml_log("[exec] render/sim_a call sites not unique (%p/%p) — executor NOT armed", (void *)g_site_render, (void *)g_site_sim_a);
        return 0;
    }
    if (!cs_add_c(g_site_render, render_pre, render_post, NULL, -100)) return 0;
    if (!cs_add_c(g_site_sim_a, sim_a_pre, sim_a_post, NULL, -100)) return 0;
    g_armed = 1;
    ml_log("[exec] armed: render site 0x%08x, sim_a site 0x%08x (main thread %lu)", (unsigned)g_site_render,
           (unsigned)g_site_sim_a, (unsigned long)g_main_tid);
    return 1;
}
