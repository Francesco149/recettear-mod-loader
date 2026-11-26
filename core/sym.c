// core/sym.c — mod.sym.  See sym.h.
#include "sym.h"
#include "mem.h"
#include "loader_internal.h"

#include <string.h>

#include "lua.h"
#include "lauxlib.h"

static uint8_t g_ok[512];   // per function: 1 = hash verified
static int g_verified;

int sym_verify(void) {
    int bad = 0;
    for (int i = 0; i < RML_SYM_NFNS && i < 512; i++) {
        const rml_sym_fn *f = &RML_SYM_FNS[i];
        const uint8_t *p = (const uint8_t *)mem_reloc(f->va);
        g_ok[i] = 0;
        if (!mem_readable(p, f->size)) { bad++; ml_log("[sym] %s 0x%08x unreadable — disabled", f->name, f->va); continue; }
        uint64_t h = 0xcbf29ce484222325ULL;
        for (uint32_t k = 0; k < f->size; k++) { h ^= p[k]; h *= 0x100000001b3ULL; }
        if (h != f->hash) { bad++; ml_log("[sym] %s 0x%08x code hash differs — disabled", f->name, f->va); continue; }
        g_ok[i] = 1;
    }
    g_verified = 1;
    ml_log("[sym] %d function(s) verified, %d disabled; %d var(s)", RML_SYM_NFNS - bad, bad, RML_SYM_NVARS);
    return bad;
}

static int find_fn(const char *n)  { for (int i = 0; i < RML_SYM_NFNS; i++) if (!strcmp(RML_SYM_FNS[i].name, n)) return i; return -1; }
static int find_var(const char *n) { for (int i = 0; i < RML_SYM_NVARS; i++) if (!strcmp(RML_SYM_VARS[i].name, n)) return i; return -1; }

uint32_t sym_va(const char *name) {
    int i = find_fn(name);
    if (i >= 0) return g_ok[i] ? (uint32_t)mem_reloc(RML_SYM_FNS[i].va) : 0;
    i = find_var(name);
    return i >= 0 ? (uint32_t)mem_reloc(RML_SYM_VARS[i].va) : 0;
}

static int l_va(lua_State *L) {
    uint32_t v = sym_va(luaL_checkstring(L, 1));
    if (v) lua_pushnumber(L, v); else lua_pushnil(L);
    return 1;
}
static int l_info(lua_State *L) {
    const char *n = luaL_checkstring(L, 1);
    int i = find_fn(n);
    if (i >= 0) {
        const rml_sym_fn *f = &RML_SYM_FNS[i];
        lua_newtable(L);
        lua_pushnumber(L, f->va);  lua_setfield(L, -2, "va");
        lua_pushstring(L, "fn");   lua_setfield(L, -2, "kind");
        lua_pushnumber(L, f->size); lua_setfield(L, -2, "size");
        lua_pushboolean(L, g_ok[i]); lua_setfield(L, -2, "ok");
        lua_pushstring(L, f->evidence); lua_setfield(L, -2, "evidence");
        lua_pushstring(L, f->note); lua_setfield(L, -2, "note");
        return 1;
    }
    i = find_var(n);
    if (i >= 0) {
        const rml_sym_var *v = &RML_SYM_VARS[i];
        lua_newtable(L);
        lua_pushnumber(L, v->va);  lua_setfield(L, -2, "va");
        lua_pushstring(L, "var");  lua_setfield(L, -2, "kind");
        lua_pushstring(L, v->type); lua_setfield(L, -2, "type");
        lua_pushboolean(L, 1);     lua_setfield(L, -2, "ok");
        lua_pushstring(L, "probe"); lua_setfield(L, -2, "evidence");
        lua_pushstring(L, v->note); lua_setfield(L, -2, "note");
        return 1;
    }
    lua_pushnil(L);
    return 1;
}
static int l_find(lua_State *L) {   // Lua pattern over names, via string.find
    const char *pat = luaL_checkstring(L, 1);
    lua_newtable(L);
    int out = lua_gettop(L), k = 0;
    lua_getglobal(L, "string"); lua_getfield(L, -1, "find"); lua_remove(L, -2);
    int fnd = lua_gettop(L);
    for (int pass = 0; pass < 2; pass++) {
        int n = pass ? RML_SYM_NVARS : RML_SYM_NFNS;
        for (int i = 0; i < n; i++) {
            const char *nm = pass ? RML_SYM_VARS[i].name : RML_SYM_FNS[i].name;
            lua_pushvalue(L, fnd); lua_pushstring(L, nm); lua_pushstring(L, pat);
            lua_call(L, 2, 1);
            int hit = !lua_isnil(L, -1);
            lua_pop(L, 1);
            if (hit) { lua_pushstring(L, nm); lua_rawseti(L, out, ++k); }
        }
    }
    lua_settop(L, out);
    return 1;
}
static int l_name_at(lua_State *L) {
    uint32_t va = (uint32_t)lua_tonumber(L, 1);
    for (int i = 0; i < RML_SYM_NFNS; i++) {
        const rml_sym_fn *f = &RML_SYM_FNS[i];
        if (va >= f->va && va < f->va + f->size) { lua_pushstring(L, f->name); lua_pushnumber(L, va - f->va); return 2; }
    }
    for (int i = 0; i < RML_SYM_NVARS; i++)
        if (RML_SYM_VARS[i].va == va) { lua_pushstring(L, RML_SYM_VARS[i].name); lua_pushnumber(L, 0); return 2; }
    lua_pushnil(L);
    return 1;
}
static int var_rw(lua_State *L, int write) {
    int i = find_var(luaL_checkstring(L, 1));
    if (i < 0) return luaL_error(L, "mod.sym: no var '%s'", lua_tostring(L, 1));
    const rml_sym_var *v = &RML_SYM_VARS[i];
    void *p = (void *)mem_reloc(v->va);
    int sz = (!strcmp(v->type, "i16") || !strcmp(v->type, "u16")) ? 2 : (!strcmp(v->type, "i8") || !strcmp(v->type, "u8")) ? 1 : 4;
    if (write ? !mem_writable(p, sz) : !mem_readable(p, sz)) { lua_pushnil(L); return 1; }
    if (!write) {
        if (!strcmp(v->type, "f32")) lua_pushnumber(L, *(float *)p);
        else if (!strcmp(v->type, "i32")) lua_pushnumber(L, *(int32_t *)p);
        else if (!strcmp(v->type, "u32")) lua_pushnumber(L, *(uint32_t *)p);
        else if (!strcmp(v->type, "i16")) lua_pushnumber(L, *(int16_t *)p);
        else if (!strcmp(v->type, "u16")) lua_pushnumber(L, *(uint16_t *)p);
        else if (!strcmp(v->type, "i8")) lua_pushnumber(L, *(int8_t *)p);
        else lua_pushnumber(L, *(uint8_t *)p);
        return 1;
    }
    double x = luaL_checknumber(L, 2);
    if (!strcmp(v->type, "f32")) *(float *)p = (float)x;
    else if (sz == 4) *(uint32_t *)p = (uint32_t)(int64_t)x;
    else if (sz == 2) *(uint16_t *)p = (uint16_t)(int64_t)x;
    else *(uint8_t *)p = (uint8_t)(int64_t)x;
    lua_pushboolean(L, 1);
    return 1;
}
static int l_get(lua_State *L) { return var_rw(L, 0); }
static int l_set(lua_State *L) { return var_rw(L, 1); }

static int g_ref = LUA_NOREF;
void sym_install_lua(lua_State *L) {
    lua_newtable(L);
    lua_pushcfunction(L, l_va);      lua_setfield(L, -2, "va");
    lua_pushcfunction(L, l_info);    lua_setfield(L, -2, "info");
    lua_pushcfunction(L, l_find);    lua_setfield(L, -2, "find");
    lua_pushcfunction(L, l_name_at); lua_setfield(L, -2, "name_at");
    lua_pushcfunction(L, l_get);     lua_setfield(L, -2, "get");
    lua_pushcfunction(L, l_set);     lua_setfield(L, -2, "set");
    g_ref = luaL_ref(L, LUA_REGISTRYINDEX);
}
void sym_push_lua(lua_State *L) { lua_rawgeti(L, LUA_REGISTRYINDEX, g_ref); }
