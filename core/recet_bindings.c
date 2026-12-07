// core/recet_bindings.c — Recettear's mod.game bindings (title / save / scene), built from the embedded
// core/lua/game.lua.  Each is a togglable binding (game_bindings.h): mod.game.disable("save") hides it.
#include "widebg.h"
#include "interp.h"
#include "game_bindings.h"
#include "lua_host.h"
#include "assets.h"
#include "executor.h"
#include "loader_internal.h"
#include "mem.h"
#include "sym.h"
#include "hooks.h"
#include "config.h"

#include <string.h>

#include "lua.h"
#include "lauxlib.h"

extern const char rml_lua_game[];
extern const char rml_lua_world[];   // S11 breadth: merged into the same builder table
static int g_builders = LUA_NOREF;

// builders get (mem, sym, hook, log, cfg_get, cfg_set): the camera binding installs call-site hooks and keeps
// loader state in rml_mods.cfg (rml.* keys)
static int l_log(lua_State *L) { ml_log("%s", luaL_checkstring(L, 1)); return 0; }
static int l_cfg_get(lua_State *L) {
    const char *v = config_mod_get(luaL_checkstring(L, 1));
    if (v) lua_pushstring(L, v); else lua_pushnil(L);
    return 1;
}
static int l_cfg_set(lua_State *L) { config_mod_set(luaL_checkstring(L, 1), luaL_optstring(L, 2, "")); return 0; }

static void build(lua_State *L, const char *id) {
    if (g_builders == LUA_NOREF) {
        if (luaL_loadbuffer(L, rml_lua_game, strlen(rml_lua_game), "=game.lua") != 0 || lua_pcall(L, 0, 1, 0) != 0) {
            ml_log("[game] game.lua failed: %s", lua_tostring(L, -1));
            lua_pop(L, 1); lua_newtable(L); return;
        }
        if (luaL_loadbuffer(L, rml_lua_world, strlen(rml_lua_world), "=world.lua") != 0 || lua_pcall(L, 0, 1, 0) != 0) {
            ml_log("[game] world.lua failed: %s", lua_tostring(L, -1));
            lua_pop(L, 1);
        } else {
            lua_pushnil(L);
            while (lua_next(L, -2)) { lua_pushvalue(L, -2); lua_insert(L, -2); lua_settable(L, -5); }
            lua_pop(L, 1);
        }
        g_builders = luaL_ref(L, LUA_REGISTRYINDEX);
    }
    lua_rawgeti(L, LUA_REGISTRYINDEX, g_builders);
    lua_getfield(L, -1, id);
    lua_remove(L, -2);
    mem_push_lua(L); sym_push_lua(L); hooks_push_table(L);
    lua_pushcfunction(L, l_log); lua_pushcfunction(L, l_cfg_get); lua_pushcfunction(L, l_cfg_set);
    lua_newtable(L); interp_push_lua(L);   // extras: the gfx interp functions (camera: interp_view)
    store_push_module(L); lua_setfield(L, -2, "store");
    assets_push_lua(L); lua_setfield(L, -2, "assets");    // sprites: sheet replacement + reload
    lua_newtable(L); widebg_push_lua(L); lua_setfield(L, -2, "screen");   // town: the place's own wide strips
    exec_push_on_ev(L, EXEC_EV_TICK); lua_setfield(L, -2, "on_tick");   // adventurers: the trip watch   // + the mod.store module (save: the run identity)
    if (lua_pcall(L, 7, 1, 0) != 0) { ml_log("[game] binding %s failed: %s", id, lua_tostring(L, -1)); lua_pop(L, 1); lua_newtable(L); }
}
static void inst_title(lua_State *L) { build(L, "title"); }
static void inst_save(lua_State *L)  { build(L, "save"); }
static void inst_scene(lua_State *L) { build(L, "scene"); }
static void inst_options(lua_State *L) { build(L, "options"); }
static void inst_camera(lua_State *L) { build(L, "camera"); }
static void inst_party(lua_State *L)  { build(L, "party"); }
#define W(n) static void inst_##n(lua_State *L) { build(L, #n); }
W(items) W(inventory) W(shop) W(customers) W(dialog) W(audio) W(guild) W(encyclopedia) W(news) W(calendar) W(dungeon) W(actors) W(orders) W(time) W(text) W(events) W(debt) W(sprites) W(adventurers) W(dungeons) W(town)
#undef W

void recet_bindings_register(void) {
    static const gb_def D[] = {
        { "title", "title menu rows / unlock scan / picker (0x49a43d, 0x49a324, 0x49b4f4)", inst_title, 1 },
        { "save",  "save.dat arena 0x56e5770 banks, checksum, live working banks",          inst_save,  1 },
        { "scene", "scene id / dialog / mode / stage / loading / pause",                     inst_scene, 1 },
        { "options", "retail's Options values (save header: music / sound / voice / message speed / skip)", inst_options, 1 },
        { "camera", "house camera: eye / target / yaw, mod camera modes in the Button-4 cycle (0x441c3e post, 0x48670f)", inst_camera, 1 },
        { "party", "Recette: position / facing, hide her billboard + shadow (0x4564d4, 0x45ae17)", inst_party, 1 },
        { "items", "item records 0x95d37d0 (name, price, rank, stats, descriptions), handles, id lookup 0x4681f6", inst_items, 1 },
        { "inventory", "storage (bank dwords 6..), dungeon bag 0x438b5ec", inst_inventory, 1 },
        { "shop", "display grid (bank 0x4e26), tables, tier, vending machines, today's sales", inst_shop, 1 },
        { "customers", "customer in service + haggle (0x730b5xx), records 0x6a5ea90, closeness, visit queue, grade 0x460672", inst_customers, 1 },
        { "dialog", "event scripts: state, script id, the line on screen (0x73652b8 rows), bubble, start 0x44ba2c", inst_dialog, 1 },
        { "audio", "BGM 0x5d1960 / 0x499200, SE request 0x499519, voice slot 0x49933c, fade", inst_audio, 1 },
        { "guild", "Merchants' Guild / Market menu (0x9642c00..), stock, expansion costs", inst_guild, 1 },
        { "encyclopedia", "encyclopedia page cursor / completion, persistent seen flags", inst_encyclopedia, 1 },
        { "news", "today's news (bank +0x275c8), headlines, booms, trend 0x4361b2", inst_news, 1 },
        { "calendar", "day / time / payments / score / merchant level + EXP", inst_calendar, 1 },
        { "dungeon", "dungeon id / floor / leader / exit / portal", inst_dungeon, 1 },
        { "actors", "dungeon actor table 0x76b970 (128 × 0xba4)", inst_actors, 1 },
        { "orders", "order slots (bank + 173560, 10 × 20 bytes): kind / days / customer / quantity, a morning event", inst_orders, 1 },
        { "time", "periods of the day (bank 0xb0fc), the owed town stop (0xb382), what a map destination costs", inst_time, 1 },
        { "text", "Tear's lessons (tuto records 0x5d1fc8): read / replace a line", inst_text, 1 },
        { "events", "event scripts: seen flags (bank +0x2d3a0), loop count 0xb0f9, fast-forward (0x46c320)", inst_events, 1 },
        { "sprites", "character sprites: descriptors 0x438ce88, formdata 0x438abe0, sheets 0x73a9b18 (overlay a custom one)", inst_sprites, 1 },
        { "adventurers", "adventurer variants: guild list 0x45c051 / 0x45cc85, names 0x5c65d4, records 0x5cc680, stats 0x73ae058, bank records +0x2ceb0", inst_adventurers, 1 },
        { "dungeons", "dungeon variants: enemylist sections 0x53f8e8, enemy records 0x5c23f0, names 0x5c65f4, guild map 0x45c051", inst_dungeons, 1 },
        { "town", "a mod place on the town map (node 7: 0x49de20, layout 0x5fd5e4, select 0x49e2fe) run as retail's unused place scene 16 (0x45e2dd / 0x45e353)", inst_town, 1 },
        { "debt", "payments: the amount 0x48d997 (scale), the night's cache 0x74b2f4c, paid 0x74b2f48", inst_debt, 1 },
    };
    for (unsigned i = 0; i < sizeof D / sizeof D[0]; i++) gb_register(&D[i]);
}
