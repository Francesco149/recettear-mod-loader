// core/callsite.c — call-site redirection (E8 rel32 rewrite).  See callsite.h.
#include "callsite.h"
#include "executor.h"
#include "mem.h"
#include "loader_internal.h"

#include <windows.h>
#include <string.h>

#include "lua.h"
#include "lauxlib.h"

#define MAX_SITES 256   // S18: 64 filled up with the rebalance mod (later hooks failed: the dungeon draw pass, fast_forward)
#define MAX_SCB   16
typedef struct { int used, id, prio, ref_pre, ref_post; cs_pre_fn pre; cs_post_fn post; void *user; } scb;
typedef struct site {
    int       used;
    uintptr_t site, target;    // the E8's address; its original callee
    uint32_t  ret;             // the caller's return address while the callee runs
    uint8_t   skip;            // set by a pre; tested by the thunk after popad
    uint8_t  *thunk;
    scb       cb[MAX_SCB];     // sorted by prio at insert
    int       ncb;
} site_t;
static site_t g_site[MAX_SITES];
static lua_State *g_L;

// ── .text scan ───────────────────────────────────────────────────────────────
static int text_range(uintptr_t *lo, uintptr_t *hi) {
    uint8_t *base = (uint8_t *)GetModuleHandleA(NULL);
    IMAGE_NT_HEADERS32 *nt = (IMAGE_NT_HEADERS32 *)(base + ((IMAGE_DOS_HEADER *)base)->e_lfanew);
    IMAGE_SECTION_HEADER *s = IMAGE_FIRST_SECTION(nt);
    for (int i = 0; i < nt->FileHeader.NumberOfSections; i++)
        if (!strncmp((const char *)s[i].Name, ".text", 8)) {
            *lo = (uintptr_t)base + s[i].VirtualAddress; *hi = *lo + s[i].Misc.VirtualSize; return 1;
        }
    return 0;
}
int cs_find_calls(uintptr_t target, uintptr_t *out, int max) {
    uintptr_t lo, hi;
    if (!text_range(&lo, &hi) || !mem_readable((void *)lo, hi - lo)) return 0;
    int n = 0;
    for (uintptr_t p = lo; p + 5 <= hi; p++) {
        if (*(const uint8_t *)p != 0xE8) continue;
        uintptr_t t = p + 5 + *(const int32_t *)(p + 1);
        if (t == target) { if (n < max && out) out[n] = p; n++; }
    }
    // a redirected site's E8 now points at our thunk: count those too
    for (int i = 0; i < MAX_SITES; i++)
        if (g_site[i].used && g_site[i].target == target) {
            int dup = 0;
            for (int k = 0; k < n && k < max; k++) if (out && out[k] == g_site[i].site) dup = 1;
            if (!dup) { if (n < max && out) out[n] = g_site[i].site; n++; }
        }
    return n;
}
uintptr_t cs_unique_site(uintptr_t target) {
    uintptr_t s[2];
    return cs_find_calls(target, s, 2) == 1 ? s[0] : 0;
}

// ── dispatch (cdecl, called from the thunk with the pushad frame) ────────────
static int lua_pre(site_t *s, scb *c, uint32_t *regs, int is_post);

static void cs_pre(site_t *s, uint32_t *regs) {
    s->skip = 0;
    if (GetCurrentThreadId() != exec_main_tid()) return;
    for (int i = 0; i < s->ncb; i++) {
        scb *c = &s->cb[i];
        if (!c->used) continue;
        if (c->pre && c->pre(regs, c->user)) s->skip = 1;
        if (c->ref_pre != LUA_NOREF && lua_pre(s, c, regs, 0)) s->skip = 1;
    }
}
static void cs_post(site_t *s, uint32_t *regs) {
    if (GetCurrentThreadId() != exec_main_tid()) return;
    for (int i = s->ncb - 1; i >= 0; i--) {
        scb *c = &s->cb[i];
        if (!c->used) continue;
        if (c->post) c->post(regs, c->user);
        if (c->ref_post != LUA_NOREF) lua_pre(s, c, regs, 1);
    }
}

// ── the per-site thunk ───────────────────────────────────────────────────────
#define THUNK_SZ 64
static uint8_t *g_pool; static size_t g_pool_off;
static uint8_t *alloc_thunk(void) {
    if (!g_pool) g_pool = (uint8_t *)VirtualAlloc(NULL, MAX_SITES * THUNK_SZ, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
    if (!g_pool || g_pool_off + THUNK_SZ > MAX_SITES * THUNK_SZ) return NULL;
    uint8_t *t = g_pool + g_pool_off; g_pool_off += THUNK_SZ; return t;
}
static void put32(uint8_t *p, uint32_t v) { memcpy(p, &v, 4); }
static void gen_thunk(site_t *s) {
    uint8_t *t = s->thunk, *p = t;
    *p++ = 0x8F; *p++ = 0x05; put32(p, (uint32_t)(uintptr_t)&s->ret); p += 4;          // pop [ret]
    *p++ = 0x60; *p++ = 0x54;                                                            // pushad; push esp
    *p++ = 0x68; put32(p, (uint32_t)(uintptr_t)s); p += 4;                              // push s
    *p++ = 0xE8; put32(p, (uint32_t)((uintptr_t)&cs_pre - ((uintptr_t)p + 4))); p += 4; // call cs_pre
    *p++ = 0x83; *p++ = 0xC4; *p++ = 0x08;                                               // add esp, 8
    *p++ = 0x61;                                                                         // popad
    *p++ = 0x80; *p++ = 0x3D; put32(p, (uint32_t)(uintptr_t)&s->skip); p += 4; *p++ = 0; // cmp byte [skip], 0
    *p++ = 0x75; *p++ = 0x05;                                                            // jne +5
    *p++ = 0xE8; put32(p, (uint32_t)(s->target - ((uintptr_t)p + 4))); p += 4;           // call orig
    *p++ = 0x60; *p++ = 0x54;                                                            // pushad; push esp
    *p++ = 0x68; put32(p, (uint32_t)(uintptr_t)s); p += 4;                              // push s
    *p++ = 0xE8; put32(p, (uint32_t)((uintptr_t)&cs_post - ((uintptr_t)p + 4))); p += 4;// call cs_post
    *p++ = 0x83; *p++ = 0xC4; *p++ = 0x08;                                               // add esp, 8
    *p++ = 0x61;                                                                         // popad
    *p++ = 0xFF; *p++ = 0x35; put32(p, (uint32_t)(uintptr_t)&s->ret); p += 4;           // push [ret]
    *p++ = 0xC3;                                                                         // ret
    FlushInstructionCache(GetCurrentProcess(), t, THUNK_SZ);
}

static site_t *site_get(uintptr_t site, int create) {
    for (int i = 0; i < MAX_SITES; i++) if (g_site[i].used && g_site[i].site == site) return &g_site[i];
    if (!create) return NULL;
    if (!mem_readable((void *)site, 5) || *(const uint8_t *)site != 0xE8) {
        ml_log("[callsite] 0x%08x is not an E8 call", (unsigned)site); return NULL;
    }
    site_t *s = NULL;
    for (int i = 0; i < MAX_SITES; i++) if (!g_site[i].used) { s = &g_site[i]; break; }
    if (!s) { ml_log("[callsite] table full (%d)", MAX_SITES); return NULL; }
    uint8_t *thunk = alloc_thunk();
    if (!thunk) { ml_log("[callsite] thunk pool exhausted"); return NULL; }
    memset(s, 0, sizeof *s);
    s->site = site; s->target = site + 5 + *(const int32_t *)(site + 1); s->thunk = thunk;
    gen_thunk(s);
    DWORD old;
    if (!VirtualProtect((void *)site, 5, PAGE_EXECUTE_READWRITE, &old)) { ml_log("[callsite] VirtualProtect failed"); return NULL; }
    int32_t rel = (int32_t)((uintptr_t)thunk - (site + 5));
    memcpy((void *)(site + 1), &rel, 4);
    VirtualProtect((void *)site, 5, old, &old);
    FlushInstructionCache(GetCurrentProcess(), (void *)site, 5);
    s->used = 1;
    ml_log("[callsite] 0x%08x -> 0x%08x redirected (thunk %p)", (unsigned)site, (unsigned)s->target, (void *)thunk);
    return s;
}

// handle = 0x20000000 | id (id < 2^24, unique per registration; survives chain reordering)
#define CS_HANDLE(id) (0x20000000 | (id))
int cs_is_handle(int h) { return (h & 0x70000000) == 0x20000000; }
static int g_next_id;

static int add_cb(site_t *s, scb c) {
    if (s->ncb >= MAX_SCB) {  // compact dead slots first
        for (int i = 0; i < s->ncb; ) {
            if (!s->cb[i].used) { memmove(&s->cb[i], &s->cb[i + 1], (s->ncb - i - 1) * sizeof(scb)); s->ncb--; }
            else i++;
        }
    }
    if (s->ncb >= MAX_SCB) { ml_log("[callsite] chain full @ 0x%08x", (unsigned)s->site); return 0; }
    int at = s->ncb;
    while (at > 0 && s->cb[at - 1].prio > c.prio) at--;   // stable: equal prio keeps registration order
    memmove(&s->cb[at + 1], &s->cb[at], (s->ncb - at) * sizeof(scb));
    c.used = 1;
    c.id = ++g_next_id;
    s->cb[at] = c;
    s->ncb++;
    return CS_HANDLE(c.id);
}

int cs_add_c(uintptr_t site, cs_pre_fn pre, cs_post_fn post, void *user, int prio) {
    site_t *s = site_get(site, 1);
    if (!s) return 0;
    scb c = { 0, 0, prio, LUA_NOREF, LUA_NOREF, pre, post, user };
    return add_cb(s, c);
}
void cs_remove(int handle) {
    if (!cs_is_handle(handle)) return;
    int id = handle & 0x00ffffff;
    for (int i = 0; i < MAX_SITES; i++) {
        site_t *s = &g_site[i];
        if (!s->used) continue;
        for (int k = 0; k < s->ncb; k++) if (s->cb[k].used && s->cb[k].id == id) {
            if (g_L) { if (s->cb[k].ref_pre != LUA_NOREF) luaL_unref(g_L, LUA_REGISTRYINDEX, s->cb[k].ref_pre);
                       if (s->cb[k].ref_post != LUA_NOREF) luaL_unref(g_L, LUA_REGISTRYINDEX, s->cb[k].ref_post); }
            s->cb[k].used = 0; s->cb[k].ref_pre = s->cb[k].ref_post = LUA_NOREF; s->cb[k].pre = NULL; s->cb[k].post = NULL;
            return;   // the redirect stays (an empty chain = one extra call/ret per pass)
        }
    }
}

// ── Lua ──────────────────────────────────────────────────────────────────────
static const char *const RNAME[8] = { "edi", "esi", "ebp", "esp", "ebx", "edx", "ecx", "eax" };

// run a Lua pre (is_post=0) or post (1); returns 1 if ctx.skip was set by a pre
static int lua_pre(site_t *s, scb *c, uint32_t *regs, int is_post) {
    lua_State *L = g_L;
    if (!L) return 0;
    int ref = is_post ? c->ref_post : c->ref_pre;
    int top = lua_gettop(L);
    lua_rawgeti(L, LUA_REGISTRYINDEX, ref);
    lua_newtable(L);
    for (int r = 0; r < 8; r++) { lua_pushnumber(L, regs[r]); lua_setfield(L, -2, RNAME[r]); }
    lua_pushnumber(L, (double)s->site);   lua_setfield(L, -2, "site");
    lua_pushnumber(L, (double)s->target); lua_setfield(L, -2, "target");
    lua_pushboolean(L, 0);                lua_setfield(L, -2, "skip");
    lua_pushvalue(L, -1);          // fn ctx ctx
    lua_insert(L, -3);             // ctx fn ctx
    int skip = 0;
    if (lua_pcall(L, 1, 0, 0) != 0) {
        ml_log("[callsite] Lua %s error @ 0x%08x (disabling): %s", is_post ? "post" : "pre", (unsigned)s->site, lua_tostring(L, -1));
        luaL_unref(L, LUA_REGISTRYINDEX, ref);
        if (is_post) c->ref_post = LUA_NOREF; else c->ref_pre = LUA_NOREF;
    } else {               // ctx (the table the callback saw) is at the top
        for (int r = 0; r < 8; r++) {
            if (r == RML_R_ESP) continue;   // never let a script move the stack
            lua_getfield(L, -1, RNAME[r]);
            if (lua_isnumber(L, -1)) regs[r] = (uint32_t)(int64_t)lua_tonumber(L, -1);
            lua_pop(L, 1);
        }
        if (!is_post) { lua_getfield(L, -1, "skip"); skip = lua_toboolean(L, -1); lua_pop(L, 1); }
    }
    lua_settop(L, top);
    return skip;
}

static int l_callsite(lua_State *L) {
    uintptr_t site = (uintptr_t)lua_tonumber(L, 1);
    luaL_checktype(L, 2, LUA_TTABLE);
    site_t *s = site_get(site, 1);
    if (!s) { lua_pushnil(L); return 1; }
    scb c = { 0, 0, 0, LUA_NOREF, LUA_NOREF, NULL, NULL, NULL };
    lua_getfield(L, 2, "prio"); c.prio = (int)lua_tointeger(L, -1); lua_pop(L, 1);
    lua_getfield(L, 2, "pre");  if (lua_isfunction(L, -1)) c.ref_pre  = luaL_ref(L, LUA_REGISTRYINDEX); else lua_pop(L, 1);
    lua_getfield(L, 2, "post"); if (lua_isfunction(L, -1)) c.ref_post = luaL_ref(L, LUA_REGISTRYINDEX); else lua_pop(L, 1);
    int h = add_cb(s, c);
    if (!h) { lua_pushnil(L); return 1; }
    lua_pushinteger(L, h);
    return 1;
}
static int l_calls_to(lua_State *L) {
    uintptr_t out[64];
    int n = cs_find_calls((uintptr_t)lua_tonumber(L, 1), out, 64);
    lua_newtable(L);
    for (int i = 0; i < n && i < 64; i++) { lua_pushnumber(L, (double)out[i]); lua_rawseti(L, -2, i + 1); }
    return 1;
}

void cs_install_lua(lua_State *L, int idx) {
    g_L = L;
    lua_pushcfunction(L, l_callsite); lua_setfield(L, idx, "callsite");
    lua_pushcfunction(L, l_calls_to); lua_setfield(L, idx, "calls_to");
}
