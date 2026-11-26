// core/recet_bindings.c — Recettear's mod.game bindings (title / save / scene), built from the embedded
// core/lua/game.lua.  Each is a togglable binding (game_bindings.h): mod.game.disable("save") hides it.
#include "game_bindings.h"
#include "lua_host.h"
#include "loader_internal.h"
#include "mem.h"
#include "sym.h"

#include <string.h>

#include "lua.h"
#include "lauxlib.h"

extern const char rml_lua_game[];
static int g_builders = LUA_NOREF;

static void build(lua_State *L, const char *id) {
    if (g_builders == LUA_NOREF) {
        if (luaL_loadbuffer(L, rml_lua_game, strlen(rml_lua_game), "=game.lua") != 0 || lua_pcall(L, 0, 1, 0) != 0) {
            ml_log("[game] game.lua failed: %s", lua_tostring(L, -1));
            lua_pop(L, 1); lua_newtable(L); return;
        }
        g_builders = luaL_ref(L, LUA_REGISTRYINDEX);
    }
    lua_rawgeti(L, LUA_REGISTRYINDEX, g_builders);
    lua_getfield(L, -1, id);
    lua_remove(L, -2);
    mem_push_lua(L); sym_push_lua(L);
    if (lua_pcall(L, 2, 1, 0) != 0) { ml_log("[game] binding %s failed: %s", id, lua_tostring(L, -1)); lua_pop(L, 1); lua_newtable(L); }
}
static void inst_title(lua_State *L) { build(L, "title"); }
static void inst_save(lua_State *L)  { build(L, "save"); }
static void inst_scene(lua_State *L) { build(L, "scene"); }
static void inst_options(lua_State *L) { build(L, "options"); }

void recet_bindings_register(void) {
    static const gb_def D[] = {
        { "title", "title menu rows / unlock scan / picker (0x49a43d, 0x49a324, 0x49b4f4)", inst_title, 1 },
        { "save",  "save.dat arena 0x56e5770 banks, checksum, live working banks",          inst_save,  1 },
        { "scene", "scene id / dialog / mode / stage / loading / pause",                     inst_scene, 1 },
        { "options", "retail's Options values (save header: music / sound / voice / message speed / skip)", inst_options, 1 },
    };
    for (unsigned i = 0; i < sizeof D / sizeof D[0]; i++) gb_register(&D[i]);
}
