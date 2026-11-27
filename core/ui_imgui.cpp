// core/ui_imgui.cpp — mod.ui: ImGui panels / windows for mods in the dev overlay (S11; sotes' mod.ui API).
//
// Our overlay renders on the engine thread inside the shim's Present (overlay.cpp), the same thread every Lua
// callback runs on, so a panel's draw function calls ImGui directly: no snapshot pipeline (sotes needs one for its
// companion window).  Widget calls outside a build are inert (they return their input).  A draw that raises is
// disabled + logged; the game and the other panels go on.
#include "imgui.h"

extern "C" {
#include "lua.h"
#include "lauxlib.h"
#include "lua_host.h"
#include "overlay.h"
#include "ui_imgui.h"
}
#include "loader_internal.h"

#include <string>
#include <vector>

namespace {
struct Panel {
    std::string name;
    int ref;          // draw fn in the registry
    int window;       // 0 = collapsing section in the loader window, 1 = own window
    int dead;         // raised once: off
    int open;         // window: shown
    unsigned builds;
    std::vector<std::string> lines;   // text the last build emitted (tests: mod.ui.last)
};
std::vector<Panel> g_panels;
Panel *g_cur;         // the panel being built (nullptr = widget calls are inert)
}

// pushes a printable form of the value at idx (LuaJIT has no luaL_tolstring)
static const char *luaL_tolstring_compat(lua_State *L, int idx) {
    idx = idx < 0 ? lua_gettop(L) + idx + 1 : idx;
    switch (lua_type(L, idx)) {
    case LUA_TNUMBER: case LUA_TSTRING: lua_pushvalue(L, idx); lua_tostring(L, -1); break;
    case LUA_TBOOLEAN: lua_pushstring(L, lua_toboolean(L, idx) ? "true" : "false"); break;
    case LUA_TNIL: lua_pushstring(L, ""); break;
    default: lua_pushstring(L, lua_typename(L, lua_type(L, idx))); break;
    }
    return lua_tostring(L, -1);
}

static void line(const char *s) { if (g_cur && g_cur->lines.size() < 512) g_cur->lines.emplace_back(s); }

static void run(Panel &p) {
    lua_State *L = lh_state();
    if (!L || p.dead) return;
    p.lines.clear();
    g_cur = &p;
    lua_rawgeti(L, LUA_REGISTRYINDEX, p.ref);
    if (lua_pcall(L, 0, 0, 0) != 0) {
        ml_log("[ui] panel '%s' failed, disabled: %s", p.name.c_str(), lua_tostring(L, -1));
        lua_pop(L, 1);
        p.dead = 1;
    }
    g_cur = nullptr;
    p.builds++;
}

extern "C" void ui_imgui_panels(void) {          // inside the loader window
    for (auto &p : g_panels) {
        if (p.window || p.dead) continue;
        if (ImGui::CollapsingHeader(p.name.c_str(), ImGuiTreeNodeFlags_DefaultOpen)) {
            ImGui::PushID(p.name.c_str());
            run(p);
            ImGui::PopID();
        }
    }
}

extern "C" void ui_imgui_windows(void) {         // after the loader window
    float y = 10;
    for (auto &p : g_panels) {
        if (!p.window || p.dead || !p.open) continue;
        ImGui::SetNextWindowPos(ImVec2(ImGui::GetIO().DisplaySize.x - 430, y), ImGuiCond_FirstUseEver);
        ImGui::SetNextWindowBgAlpha(0.85f);
        y += 40;
        bool open = true;
        if (ImGui::Begin(p.name.c_str(), &open, ImGuiWindowFlags_AlwaysAutoResize)) run(p);   // fits its content (a fixed first size left it one row tall)
        ImGui::End();
        if (!open) p.open = 0;
    }
}

// ── Lua ──
static int add(lua_State *L, int window) {
    const char *name = luaL_checkstring(L, 1);
    luaL_checktype(L, 2, LUA_TFUNCTION);
    for (auto &p : g_panels)
        if (p.name == name) {                       // re-register (a mod reload): replace the draw fn
            luaL_unref(L, LUA_REGISTRYINDEX, p.ref);
            lua_pushvalue(L, 2); p.ref = luaL_ref(L, LUA_REGISTRYINDEX);
            p.dead = 0; p.window = window; p.open = 1;
            lua_pushstring(L, name); return 1;
        }
    lua_pushvalue(L, 2);
    Panel p; p.name = name; p.ref = luaL_ref(L, LUA_REGISTRYINDEX); p.window = window; p.dead = 0; p.open = 1; p.builds = 0;
    g_panels.push_back(p);
    lua_pushstring(L, name);                        // the handle = the name
    return 1;
}
static int l_panel(lua_State *L)  { return add(L, 0); }
static int l_window(lua_State *L) { return add(L, 1); }
static Panel *find(lua_State *L, int i) {
    const char *n = luaL_checkstring(L, i);
    for (auto &p : g_panels) if (p.name == n) return &p;
    return nullptr;
}
static int l_remove(lua_State *L) {
    const char *n = luaL_checkstring(L, 1);
    for (size_t i = 0; i < g_panels.size(); i++)
        if (g_panels[i].name == n) {
            luaL_unref(L, LUA_REGISTRYINDEX, g_panels[i].ref);
            g_panels.erase(g_panels.begin() + i);
            lua_pushboolean(L, 1); return 1;
        }
    lua_pushboolean(L, 0); return 1;
}
static int l_open(lua_State *L) {               // open(name [, on]) → shown; windows only (panels follow the overlay)
    Panel *p = find(L, 1);
    if (!p) return 0;
    if (lua_gettop(L) >= 2) p->open = lua_toboolean(L, 2);
    lua_pushboolean(L, p->open); return 1;
}
static int l_show(lua_State *L) { lua_pushboolean(L, overlay_show(lua_isnoneornil(L, 1) ? -1 : lua_toboolean(L, 1))); return 1; }
static int l_stats(lua_State *L) {              // stats() → {build_ms, lua_ms, draw_ms, builds, draws} (the last second)
    double v[6]; overlay_stats(v);
    static const char *K[] = { "build_ms", "lua_ms", "draw_ms", "builds", "draws", "present_ms" };
    lua_newtable(L);
    for (int i = 0; i < 6; i++) { lua_pushnumber(L, v[i]); lua_setfield(L, -2, K[i]); }
    return 1;
}
static int l_last(lua_State *L) {               // last(name) → {builds, dead, lines = {…}} — tests
    Panel *p = find(L, 1);
    if (!p) return 0;
    lua_newtable(L);
    lua_pushinteger(L, p->builds); lua_setfield(L, -2, "builds");
    lua_pushboolean(L, p->dead);   lua_setfield(L, -2, "dead");
    lua_newtable(L);
    for (size_t i = 0; i < p->lines.size(); i++) { lua_pushstring(L, p->lines[i].c_str()); lua_rawseti(L, -2, (int)i + 1); }
    lua_setfield(L, -2, "lines");
    return 1;
}
static int l_list(lua_State *L) {
    lua_newtable(L);
    int i = 1;
    for (auto &p : g_panels) { lua_pushstring(L, p.name.c_str()); lua_rawseti(L, -2, i++); }
    return 1;
}

// widgets — each returns its new state; inert outside a build
static int l_text(lua_State *L) { const char *s = luaL_checkstring(L, 1); if (g_cur) { ImGui::TextUnformatted(s); line(s); } return 0; }
static int l_text_disabled(lua_State *L) { const char *s = luaL_checkstring(L, 1); if (g_cur) { ImGui::TextDisabled("%s", s); line(s); } return 0; }
static int l_text_wrapped(lua_State *L) { const char *s = luaL_checkstring(L, 1); if (g_cur) { ImGui::TextWrapped("%s", s); line(s); } return 0; }
static int l_text_colored(lua_State *L) {
    float r = (float)luaL_checknumber(L, 1), g = (float)luaL_checknumber(L, 2), b = (float)luaL_checknumber(L, 3), a = (float)luaL_checknumber(L, 4);
    const char *s = luaL_checkstring(L, 5);
    if (g_cur) { ImGui::TextColored(ImVec4(r, g, b, a), "%s", s); line(s); }
    return 0;
}
static int l_bullet(lua_State *L) { const char *s = luaL_checkstring(L, 1); if (g_cur) { ImGui::BulletText("%s", s); line(s); } return 0; }
static int l_separator(lua_State *) { if (g_cur) ImGui::Separator(); return 0; }
static int l_spacing(lua_State *) { if (g_cur) ImGui::Spacing(); return 0; }
static int l_same_line(lua_State *) { if (g_cur) ImGui::SameLine(); return 0; }
static int l_button(lua_State *L) {
    const char *s = luaL_checkstring(L, 1);
    bool r = g_cur && ImGui::Button(s, ImVec2((float)luaL_optnumber(L, 2, 0), (float)luaL_optnumber(L, 3, 0)));
    lua_pushboolean(L, r); return 1;
}
static int l_small_button(lua_State *L) { const char *s = luaL_checkstring(L, 1); lua_pushboolean(L, g_cur && ImGui::SmallButton(s)); return 1; }
static int l_checkbox(lua_State *L) {
    const char *s = luaL_checkstring(L, 1);
    bool v = lua_toboolean(L, 2), ch = g_cur && ImGui::Checkbox(s, &v);
    lua_pushboolean(L, v); lua_pushboolean(L, ch); return 2;
}
static int l_slider_int(lua_State *L) {
    const char *s = luaL_checkstring(L, 1);
    int v = (int)luaL_checkinteger(L, 2), lo = (int)luaL_checkinteger(L, 3), hi = (int)luaL_checkinteger(L, 4);
    bool ch = g_cur && ImGui::SliderInt(s, &v, lo, hi);
    lua_pushinteger(L, v); lua_pushboolean(L, ch); return 2;
}
static int l_slider_float(lua_State *L) {
    const char *s = luaL_checkstring(L, 1);
    float v = (float)luaL_checknumber(L, 2), lo = (float)luaL_checknumber(L, 3), hi = (float)luaL_checknumber(L, 4);
    bool ch = g_cur && ImGui::SliderFloat(s, &v, lo, hi);
    lua_pushnumber(L, v); lua_pushboolean(L, ch); return 2;
}
static int l_progress(lua_State *L) {
    float f = (float)luaL_checknumber(L, 1);
    const char *t = luaL_optstring(L, 2, nullptr);
    if (g_cur) { ImGui::ProgressBar(f, ImVec2(-1, 0), t); if (t) line(t); }
    return 0;
}
static int l_tree(lua_State *L) {               // tree(label, fn [, open]) — a collapsible node (open = its first state)
    const char *s = luaL_checkstring(L, 1);
    luaL_checktype(L, 2, LUA_TFUNCTION);
    if (g_cur && lua_toboolean(L, 3)) ImGui::SetNextItemOpen(true, ImGuiCond_FirstUseEver);
    if (g_cur && ImGui::TreeNode(s)) {
        lua_pushvalue(L, 2);
        int e = lua_pcall(L, 0, 0, 0);
        ImGui::TreePop();
        if (e) return lua_error(L);
    }
    return 0;
}
static int l_columns(lua_State *L) {            // table(id, {"h1","h2",…}, rows) — rows = {{c1, c2, …}, …}
    const char *id = luaL_checkstring(L, 1);
    luaL_checktype(L, 2, LUA_TTABLE);
    luaL_checktype(L, 3, LUA_TTABLE);
    int nc = (int)lua_objlen(L, 2);
    if (!g_cur || nc <= 0 || nc > 16) return 0;
    if (ImGui::BeginTable(id, nc, ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingFixedFit)) {
        for (int c = 1; c <= nc; c++) { lua_rawgeti(L, 2, c); ImGui::TableSetupColumn(lua_tostring(L, -1) ? lua_tostring(L, -1) : ""); lua_pop(L, 1); }
        ImGui::TableHeadersRow();
        int nr = (int)lua_objlen(L, 3);
        for (int r = 1; r <= nr; r++) {
            lua_rawgeti(L, 3, r);
            if (lua_istable(L, -1)) {
                ImGui::TableNextRow();
                std::string all;
                for (int c = 1; c <= nc; c++) {
                    lua_rawgeti(L, -1, c);
                    const char *s = luaL_tolstring_compat(L, -1);
                    ImGui::TableSetColumnIndex(c - 1);
                    ImGui::TextUnformatted(s);
                    if (c > 1) all += " | ";
                    all += s;
                    lua_pop(L, 2);
                }
                line(all.c_str());
            }
            lua_pop(L, 1);
        }
        ImGui::EndTable();
    }
    return 0;
}

extern "C" void ui_imgui_push(lua_State *L) {   // fills the table on top (mod.ui)
    static const luaL_Reg F[] = {
        { "panel", l_panel }, { "window", l_window }, { "remove", l_remove }, { "open", l_open }, { "show", l_show },
        { "last", l_last }, { "list", l_list }, { "stats", l_stats },
        { "text", l_text }, { "text_disabled", l_text_disabled }, { "text_wrapped", l_text_wrapped },
        { "text_colored", l_text_colored }, { "bullet", l_bullet }, { "separator", l_separator }, { "spacing", l_spacing },
        { "same_line", l_same_line }, { "button", l_button }, { "small_button", l_small_button }, { "checkbox", l_checkbox },
        { "slider_int", l_slider_int }, { "slider_float", l_slider_float }, { "progress", l_progress }, { "tree", l_tree },
        { "table", l_columns },
        { nullptr, nullptr } };
    for (const luaL_Reg *f = F; f->name; f++) { lua_pushcfunction(L, f->func); lua_setfield(L, -2, f->name); }
}
