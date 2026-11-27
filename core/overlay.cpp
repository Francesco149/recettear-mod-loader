// core/overlay.cpp — the ImGui dev overlay (DX9).  See overlay.h.
#include <windows.h>
#include <d3d9.h>

#include "imgui.h"
#include "backends/imgui_impl_dx9.h"
#include "backends/imgui_impl_win32.h"

extern "C" {
#include "overlay.h"
#include "gfx.h"
#include "edition.h"
#include "executor.h"
#include "lockstep.h"
#include "ui_imgui.h"
}
#include "loader_internal.h"

extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam);

static IDirect3DDevice9 *g_dev;
static HWND g_hwnd;
static int g_ready, g_visible, g_lost;
static float g_ft[120];
static int g_fti;
// The UI is built once per game frame (60/s): the presents in between (high refresh replays, core/interp.h) draw
// the same ImDrawData again.  Building per present ran every mod panel's Lua 144 times a second.
static uint32_t g_built_frame;
static double g_built_at, g_last_present;
static int g_have_draw;
static struct { double build, lua, draw; unsigned builds, draws; } g_acc, g_stat;   // ms sums → per-second means
static double g_stat_at;

static double now_ms(void) {
    static LARGE_INTEGER f;
    LARGE_INTEGER c;
    if (!f.QuadPart) QueryPerformanceFrequency(&f);
    QueryPerformanceCounter(&c);
    return (double)c.QuadPart * 1000.0 / (double)f.QuadPart;
}

extern "C" void overlay_attach(IDirect3DDevice9 *dev, void *hwnd) { g_dev = dev; g_hwnd = (HWND)hwnd; }

static int ensure_init(void) {
    if (g_ready) return 1;
    if (!g_dev || !g_hwnd) return 0;
    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO &io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.LogFilename = nullptr;
    ImGui::StyleColorsDark();
    if (!ImGui_ImplWin32_Init(g_hwnd) || !ImGui_ImplDX9_Init(g_dev)) {
        ml_log("[overlay] ImGui init failed");
        ImGui::DestroyContext();
        g_dev = nullptr;
        return 0;
    }
    g_ready = 1;
    ml_log("[overlay] ImGui %s up (DX9)", IMGUI_VERSION);
    return 1;
}

extern "C" void overlay_detach(void) {
    if (g_ready) { ImGui_ImplDX9_Shutdown(); ImGui_ImplWin32_Shutdown(); ImGui::DestroyContext(); }
    g_ready = 0; g_dev = nullptr;
}
extern "C" void overlay_lost(void)     { if (g_ready && !g_lost) { ImGui_ImplDX9_InvalidateDeviceObjects(); g_lost = 1; g_have_draw = 0; } }
extern "C" void overlay_restored(void) { if (g_ready && g_lost) { ImGui_ImplDX9_CreateDeviceObjects(); g_lost = 0; } }
extern "C" int  overlay_visible(void)  { return g_visible && g_dev && !g_lost; }
extern "C" int  overlay_show(int on) {   // mod.ui.show: -1 = query
    if (on >= 0 && g_dev) { g_visible = on && ensure_init(); ml_log("[overlay] %s (mod.ui.show)", g_visible ? "shown" : "hidden"); }
    return g_visible;
}
extern "C" int  overlay_wants_keys(void) { return g_visible && g_ready && ImGui::GetIO().WantCaptureKeyboard; }

extern "C" int overlay_wndproc(void *h, unsigned m, uintptr_t w, intptr_t l) {
    if ((m == WM_KEYDOWN || m == WM_SYSKEYDOWN) && w == VK_F10) {
        if (!(l & 0x40000000) && g_dev) {
            g_visible = !g_visible && ensure_init();
            ml_log("[overlay] %s", g_visible ? "shown" : "hidden");
        }
        return 1;   // F10 is ours either way (DefWindowProc would enter menu mode)
    }
    if (m == WM_SYSKEYUP && w == VK_F10) return 1;
    if (!g_visible || !g_ready) return 0;
    ImGui_ImplWin32_WndProcHandler((HWND)h, m, (WPARAM)w, (LPARAM)l);
    ImGuiIO &io = ImGui::GetIO();
    if (io.WantCaptureMouse && m >= WM_MOUSEFIRST && m <= WM_MOUSELAST) return 1;
    if (io.WantCaptureKeyboard && (m == WM_KEYDOWN || m == WM_KEYUP || m == WM_CHAR || m == WM_SYSKEYDOWN || m == WM_SYSKEYUP)) return 1;
    return 0;
}

static const char *display_name(int d) {
    return d == GFX_WINDOWED ? "windowed" : d == GFX_BORDERLESS ? "borderless" : d == GFX_EXCLUSIVE ? "exclusive" : "retail";
}

extern "C" void overlay_stats(double *out) {   // build / lua / draw ms (means over the last second), builds/s, draws/s
    out[0] = g_stat.builds ? g_stat.build / g_stat.builds : 0;
    out[1] = g_stat.builds ? g_stat.lua / g_stat.builds : 0;
    out[2] = g_stat.draws ? g_stat.draw / g_stat.draws : 0;
    out[3] = g_stat.builds; out[4] = g_stat.draws;
    double ps = 0; int pn = 0;
    for (int i = 0; i < 120; i++) if (g_ft[i] > 0) { ps += g_ft[i]; pn++; }
    out[5] = pn ? ps / pn : 0;   // present interval, mean of the last 120
}

static void build(double t0) {
    ImGui_ImplDX9_NewFrame();
    ImGui_ImplWin32_NewFrame();
    ImGui::NewFrame();
    ImGuiIO &io = ImGui::GetIO();
    double lua = 0;

    ImGui::SetNextWindowPos(ImVec2(10, 10), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowBgAlpha(0.85f);
    if (ImGui::Begin("Recettear Mod Loader", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        double st[6]; overlay_stats(st);
        float pms = (float)st[5];
        ImGui::Text("%s %s  api %s  edition %s", RML_ML_NAME, RML_ML_VERSION, RML_API_VERSION, edition_tag());
        ImGui::Text("present %.1f fps (%.2f ms)", pms > 0 ? 1000.0f / pms : 0.0f, pms);
        ImGui::PlotLines("##ft", g_ft, 120, g_fti, "present ms", 0.0f, 50.0f, ImVec2(320, 50));
        ImGui::Text("tick %u  frame %u%s", exec_tick(), exec_frame(), ls_active() ? "  [lockstep]" : "");
        ImGui::Text("overlay  build %.2f ms x %u/s (mods %.2f)  draw %.2f ms x %u/s",
                    g_stat.builds ? g_stat.build / g_stat.builds : 0.0, g_stat.builds,
                    g_stat.builds ? g_stat.lua / g_stat.builds : 0.0,
                    g_stat.draws ? g_stat.draw / g_stat.draws : 0.0, g_stat.draws);
        if (ImGui::CollapsingHeader("Display", ImGuiTreeNodeFlags_DefaultOpen)) {
            ImGui::Text("backend   d3d%d (d3d8to9 -> D3D9)", g_gfx.backend);
            ImGui::Text("display   %s", display_name(g_gfx.display));
            ImGui::Text("output    %d x %d", g_gfx.out_w, g_gfx.out_h);
            ImGui::Text("picture   %d x %d at (%d, %d)", g_gfx.base_w, g_gfx.base_h, g_gfx.off_x, g_gfx.off_y);
            ImGui::Text("scale     %dx  -> game buffer %d x %d", g_gfx.scale, g_gfx.game_w, g_gfx.game_h);
            ImGui::Text("vsync     %s   refresh %d", g_gfx.vsync ? "on" : "off", g_gfx.refresh);
            ImGui::Text("depth     %s", g_gfx.depth24 ? "D24S8" : "retail (D16)");
            ImGui::Text("retail    %d x %d %s", g_gfx.retail_w, g_gfx.retail_h, g_gfx.retail_windowed ? "windowed" : "fullscreen");
        }
        double l0 = now_ms();
        ui_imgui_panels();
        lua += now_ms() - l0;
        ImGui::TextDisabled("F10 hides this.  Settings: rml_loader.cfg (live page: the display mod, S5).");
    }
    ImGui::End();
    double l0 = now_ms();
    ui_imgui_windows();
    lua += now_ms() - l0;
    (void)io;
    ImGui::EndFrame();
    ImGui::Render();
    g_have_draw = 1;
    g_acc.build += now_ms() - t0; g_acc.lua += lua; g_acc.builds++;
}

extern "C" void overlay_render(void) {
    if (!overlay_visible() || !ensure_init()) return;
    double t0 = now_ms();
    if (g_last_present > 0) { g_ft[g_fti] = (float)(t0 - g_last_present); g_fti = (g_fti + 1) % 120; }
    g_last_present = t0;
    if (t0 - g_stat_at >= 1000.0) { g_stat = g_acc; g_acc = {}; g_stat_at = t0; }
    // a new game frame (or none for 100 ms: a stalled / paused game keeps a live UI)
    uint32_t f = exec_frame();
    if (!g_have_draw || f != g_built_frame || t0 - g_built_at >= 100.0) {
        g_built_frame = f; g_built_at = t0;
        build(t0);
    }
    double d0 = now_ms();
    ImGui_ImplDX9_RenderDrawData(ImGui::GetDrawData());
    g_acc.draw += now_ms() - d0; g_acc.draws++;
}
