// core/ui_imgui.h — mod.ui ImGui panels / windows for mods (S11).  See ui_imgui.cpp.
#ifndef RML_UI_IMGUI_H
#define RML_UI_IMGUI_H
struct lua_State;
void ui_imgui_push(struct lua_State *L);   // fills the table on top of the stack (mod.ui)
void ui_imgui_panels(void);                // overlay: inside the loader window
void ui_imgui_windows(void);               // overlay: after it
#endif
