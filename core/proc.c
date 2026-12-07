// core/proc.c — mod.proc (S9): a mod runs a helper program in the background (an HD texture pack build, a converter)
// and polls it.  No console window, below-normal priority, inside a job object that closes with the game (a helper
// never outlives it; long jobs should be resumable).  Mods are trusted code (the loader's consent model): this only
// spares them the Win32 plumbing.
//
//   mod.proc.spawn(exe, {arg, …}[, {cwd = dir, priority = "low" | "normal"}]) → id | nil, err
//   mod.proc.poll(id) → "running" | exit code (number) | nil (unknown id)
//   mod.proc.kill(id)   → true (terminates it; poll then gives its code)
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "proc.h"
#include "loader_internal.h"

#include "lua.h"
#include "lauxlib.h"

#define NPROC 8
static HANDLE g_proc[NPROC];
static HANDLE g_job;

// one argument quoted for CommandLineToArgvW / the MSVC runtime: backslashes double only before a quote
static size_t quote_arg(char *d, size_t cap, const char *s) {
    size_t k = 0;
#define PUT(c) do { if (k + 1 < cap) d[k] = (c); k++; } while (0)
    PUT('"');
    for (const char *p = s;; p++) {
        size_t bs = 0;
        while (*p == '\\') { bs++; p++; }
        if (!*p) { for (size_t i = 0; i < bs * 2; i++) PUT('\\'); break; }
        if (*p == '"') { for (size_t i = 0; i < bs * 2 + 1; i++) PUT('\\'); PUT('"'); }
        else { for (size_t i = 0; i < bs; i++) PUT('\\'); PUT(*p); }
    }
    PUT('"');
#undef PUT
    if (k < cap) d[k] = 0; else if (cap) d[cap - 1] = 0;
    return k;
}

static int l_spawn(lua_State *L) {
    const char *exe = luaL_checkstring(L, 1);
    luaL_checktype(L, 2, LUA_TTABLE);
    const char *cwd = NULL;
    int low = 1;
    if (lua_istable(L, 3)) {
        lua_getfield(L, 3, "cwd");
        if (lua_isstring(L, -1)) cwd = lua_tostring(L, -1);
        lua_pop(L, 1);
        lua_getfield(L, 3, "priority");
        if (lua_isstring(L, -1) && !strcmp(lua_tostring(L, -1), "normal")) low = 0;
        lua_pop(L, 1);
    }
    int slot = -1;
    for (int i = 0; i < NPROC; i++) if (!g_proc[i]) { slot = i; break; }
    if (slot < 0) { lua_pushnil(L); lua_pushliteral(L, "too many helper processes"); return 2; }
    size_t cap = 32768, k = 0;
    char *cmd = malloc(cap);
    if (!cmd) return luaL_error(L, "out of memory");
    k += quote_arg(cmd + k, cap - k, exe);
    int n = (int)lua_objlen(L, 2);
    for (int i = 1; i <= n && k + 2 < cap; i++) {
        lua_rawgeti(L, 2, i);
        const char *a = lua_tostring(L, -1);
        cmd[k++] = ' ';
        k += quote_arg(cmd + k, cap - k, a ? a : "");
        lua_pop(L, 1);
    }
    if (k >= cap) { free(cmd); lua_pushnil(L); lua_pushliteral(L, "command line too long"); return 2; }
    if (!g_job) {
        g_job = CreateJobObjectA(NULL, NULL);
        JOBOBJECT_EXTENDED_LIMIT_INFORMATION li;
        memset(&li, 0, sizeof li);
        li.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
        if (g_job) SetInformationJobObject(g_job, JobObjectExtendedLimitInformation, &li, sizeof li);
    }
    STARTUPINFOA si;
    PROCESS_INFORMATION pi;
    memset(&si, 0, sizeof si);
    si.cb = sizeof si;
    si.dwFlags = STARTF_USESHOWWINDOW;
    si.wShowWindow = SW_HIDE;
    DWORD flags = CREATE_NO_WINDOW | CREATE_SUSPENDED | (low ? BELOW_NORMAL_PRIORITY_CLASS : 0);
    BOOL ok = CreateProcessA(NULL, cmd, NULL, NULL, FALSE, flags, NULL, cwd, &si, &pi);
    DWORD err = GetLastError();
    free(cmd);
    if (!ok) { lua_pushnil(L); lua_pushfstring(L, "CreateProcess failed (%d)", (int)err); return 2; }
    if (g_job) AssignProcessToJobObject(g_job, pi.hProcess);
    ResumeThread(pi.hThread);
    CloseHandle(pi.hThread);
    g_proc[slot] = pi.hProcess;
    ml_log("[proc] started %s (pid %lu)", exe, (unsigned long)pi.dwProcessId);
    lua_pushinteger(L, slot + 1);
    return 1;
}
static HANDLE get(lua_State *L) {
    int id = (int)luaL_checkinteger(L, 1);
    return id >= 1 && id <= NPROC ? g_proc[id - 1] : NULL;
}
static int l_poll(lua_State *L) {
    HANDLE h = get(L);
    if (!h) { lua_pushnil(L); return 1; }
    DWORD code = 0;
    if (WaitForSingleObject(h, 0) == WAIT_TIMEOUT) { lua_pushliteral(L, "running"); return 1; }
    GetExitCodeProcess(h, &code);
    lua_pushinteger(L, (lua_Integer)(int)code);
    return 1;
}
static int l_kill(lua_State *L) {
    HANDLE h = get(L);
    if (h) TerminateProcess(h, 1);
    lua_pushboolean(L, h != NULL);
    return 1;
}
void proc_push_lua(lua_State *L) {
    lua_newtable(L);
    lua_pushcfunction(L, l_spawn); lua_setfield(L, -2, "spawn");
    lua_pushcfunction(L, l_poll);  lua_setfield(L, -2, "poll");
    lua_pushcfunction(L, l_kill);  lua_setfield(L, -2, "kill");
}
