// core/loader.c — Recettear Mod Loader host (proxy d3d8.dll).
//
// The game imports d3d8.dll directly (both the Steam exe and the Steamless-unpacked one), so Windows
// loads THIS from the game dir.  Two phases:
//
//   DllMain        logging + the crash tracer only.  On the Steam exe the imports resolve inside
//                  SteamStub's `.bind` entry, BEFORE it decrypts .text: never read/hash/hook code here.
//   bring-up       the game's first Direct3DCreate8 (device-creation fn 0x47ac6a, main thread, once;
//                  the ini is read and the window exists; no texture or frame yet).  Load the real
//                  d3d8 (or `chain=`), detect the edition, read the cfg, start Lua, scan mods\, arm the
//                  executor (tick hook) and the dev server, then hand the game a wrapped factory.
//
// The other d3d8 exports forward to the real DLL through asm jump thunks (no signature needed).
//
//   nix develop --command make -C core        # -> ../build/d3d8.dll
//
// Install: d3d8.dll beside the exe (+ mods\).  Log: rml.log beside the exe.
#define CINTERFACE
#include <windows.h>
#include <d3d8.h>

#include "loader_internal.h"
#include "lua_host.h"
#include "executor.h"
#include "config.h"
#include "mem.h"
#include "native_bridge.h"
#include "devserver.h"
#include "edition.h"
#include "d3d8_wrap.h"
#include "crashlog.h"
#include "lockstep.h"
#include "sym.h"
#include "input.h"
#include "gfx.h"
#include "wide.h"
#include "d3d9_shim.h"
#include "bgmloop.h"
#include "setup.h"
#include "bootui.h"

#include <stdio.h>
#include <string.h>
#include <stdarg.h>

char        g_gamedir[MAX_PATH];   // our dir (= game dir), trailing '\'
static char g_logpath[MAX_PATH];

// ml_log is called from several threads (main, dev server).  It re-opens the file per line (survives a
// crash), so serialize the append.
static CRITICAL_SECTION g_log_cs;
static int              g_log_cs_init;

void ml_log(const char *fmt, ...) {
    if (g_log_cs_init) EnterCriticalSection(&g_log_cs);
    FILE *f = fopen(g_logpath, "a");
    if (f) {
        va_list ap; va_start(ap, fmt); vfprintf(f, fmt, ap); va_end(ap);
        fputc('\n', f); fclose(f);
    }
    if (g_log_cs_init) LeaveCriticalSection(&g_log_cs);
}

// ── the real d3d8 ────────────────────────────────────────────────────────────
typedef IDirect3D8 *(WINAPI *PFN_Create8)(UINT);
static HMODULE g_real;
static const char *const FWD_NAMES[] = { "ValidatePixelShader", "ValidateVertexShader", "DebugSetMute",
                                         "Direct3D8EnableMaximizedWindowedModeShim" };
#define NFWD (sizeof FWD_NAMES / sizeof FWD_NAMES[0])
void *g_fwd_ptr[NFWD] asm("rml_fwd_ptr");

// Load the system d3d8 by full path (or rml_loader.cfg `chain=` — another proxy such as DXVK's or
// ReShade's, relative to the game dir or absolute).  Idempotent.  Called from the first export call
// (never DllMain: LoadLibrary under the loader lock).
static int g_cfg_loaded;
static void cfg_once(void) { if (!g_cfg_loaded) { g_cfg_loaded = 1; config_load(g_gamedir); } }

static HMODULE load_real(void) {
    if (g_real) return g_real;
    cfg_once();
    char path[MAX_PATH] = "";
    const char *chain = config_get_str("chain", "");
    if (chain && *chain) {
        if (chain[1] == ':' || chain[0] == '\\') _snprintf(path, MAX_PATH, "%s", chain);
        else _snprintf(path, MAX_PATH, "%s%s", g_gamedir, chain);
    } else {
        UINT n = GetSystemDirectoryA(path, MAX_PATH);
        _snprintf(path + n, MAX_PATH - n, "\\d3d8.dll");
    }
    g_real = LoadLibraryA(path);
    ml_log("[d3d] real d3d8: %s -> %p", path, (void *)g_real);
    if (g_real)
        for (unsigned i = 0; i < NFWD; i++) g_fwd_ptr[i] = (void *)GetProcAddress(g_real, FWD_NAMES[i]);
    return g_real;
}
void rml_fwd_resolve(void) asm("rml_fwd_resolve");
void rml_fwd_resolve(void) { load_real(); }

// Jump thunks for the exports we don't wrap: resolve once (registers preserved), then tail-jump with
// the caller's stack untouched.  A missing target returns 0 (E_FAIL-ish for the HRESULT ones).
#define FWD_THUNK(i, name)                                   \
    __asm__(".text\n.globl _rml_fwd_" #name "\n"             \
            "_rml_fwd_" #name ":\n"                          \
            "  cmpl $0, rml_fwd_ptr+" #i "*4\n"              \
            "  jne 1f\n"                                     \
            "  pushal\n  call rml_fwd_resolve\n  popal\n"    \
            "  cmpl $0, rml_fwd_ptr+" #i "*4\n"              \
            "  jne 1f\n"                                     \
            "  movl $0x80004005, %eax\n  ret\n"              \
            "1:\n  jmp *rml_fwd_ptr+" #i "*4\n");
FWD_THUNK(0, ValidatePixelShader)
FWD_THUNK(1, ValidateVertexShader)
FWD_THUNK(2, DebugSetMute)
FWD_THUNK(3, Direct3D8EnableMaximizedWindowedModeShim)
// NB: a missing-target `ret` cannot pop stdcall args; only reachable if the system d3d8 lacks the
// export, which no Windows/wine d3d8 does.

// ── mods ─────────────────────────────────────────────────────────────────────
// Native mod: mods\<name>.dll exporting RmlModInit.  Probe the export without running its DllMain
// (DONT_RESOLVE_DLL_REFERENCES), then load for real and defer RmlModInit to the first tick.
static int load_native(const char *filename) {
    char full[MAX_PATH];
    _snprintf(full, MAX_PATH, "%smods\\%s", g_gamedir, filename);
    HMODULE probe = LoadLibraryExA(full, NULL, DONT_RESOLVE_DLL_REFERENCES);
    if (!probe) { ml_log("[loader] native FAILED mods\\%s (err %lu)", filename, GetLastError()); return 0; }
    int has_init = GetProcAddress(probe, RML_MOD_INIT_NAME) != NULL;
    FreeLibrary(probe);
    if (!has_init) { ml_log("[loader] SKIP mods\\%s — no %s export (not a mod-API DLL)", filename, RML_MOD_INIT_NAME); return 0; }
    HMODULE m = LoadLibraryExA(full, NULL, LOAD_WITH_ALTERED_SEARCH_PATH);
    if (!m) { ml_log("[loader] native FAILED mods\\%s (err %lu)", filename, GetLastError()); return 0; }
    FARPROC pf = GetProcAddress(m, RML_MOD_INIT_NAME);
    RmlModInitFn init = NULL;
    if (pf) memcpy(&init, &pf, sizeof init);
    if (!init) return 0;
    exec_defer_native(filename, init);
    ml_log("[loader] native mods\\%s -> %p (RmlModInit deferred to the first frame)", filename, (void *)m);
    return 1;
}

// rml_mods.cfg `rml.enabled.<name> = false` (the launcher's per-mod switch): the mod stays installed, isn't loaded.
static int mod_off(const char *name) {
    char key[160];
    _snprintf(key, sizeof key, "rml.enabled.%s", name); key[sizeof key - 1] = 0;
    const char *v = config_mod_get(key);
    if (!v || !(v[0] == '0' || !_stricmp(v, "false") || !_stricmp(v, "off") || !_stricmp(v, "no"))) return 0;
    ml_log("[loader] mods\\%s is switched off (rml_mods.cfg %s) - not loaded", name, key);
    return 1;
}

// Lua mod: mods\<name>\init.lua, run on the engine thread at the first frame.
static int load_lua_dir(const char *dirname) {
    char init[MAX_PATH], moddir[MAX_PATH];
    if (mod_off(dirname)) return 0;
    _snprintf(moddir, MAX_PATH, "%smods\\%s", g_gamedir, dirname);
    _snprintf(init, MAX_PATH, "%s\\init.lua", moddir);
    if (GetFileAttributesA(init) == INVALID_FILE_ATTRIBUTES) return 0;
    if (!setup_mod(dirname, moddir)) return 0;   // a pending first-time setup (setup.lua): asked + run here, synchronously
    exec_defer_mod(dirname, moddir, init);
    return 1;
}

static void scan_mods(int *nn, int *nl) {
    char pat[MAX_PATH];
    WIN32_FIND_DATAA fd;
    _snprintf(pat, MAX_PATH, "%smods\\*", g_gamedir);
    HANDLE h = FindFirstFileA(pat, &fd);
    if (h == INVALID_HANDLE_VALUE) { ml_log("[loader] no mods\\ folder — loader services only"); return; }
    do {
        const char *nm = fd.cFileName;
        if (!strcmp(nm, ".") || !strcmp(nm, "..")) continue;
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) *nl += load_lua_dir(nm);
        else {
            size_t n = strlen(nm);
            if (n > 4 && n < 120 && !_stricmp(nm + n - 4, ".dll")) {
                char base[128];
                memcpy(base, nm, n - 4); base[n - 4] = 0;
                if (!mod_off(base)) *nn += load_native(nm);
            }
        }
    } while (FindNextFileA(h, &fd));
    FindClose(h);
}

// ── safe boot: hold L1 (any XInput pad: the Deck's controls under Proton) or Shift while the game starts ──
// = a one-time stock run: the loader passes straight through to the real d3d8, nothing hooked or loaded (the
// rescue when a mod or the loader breaks the game and no launcher is at hand).  Checked once, at bring-up.
static int g_safe;

typedef struct { WORD buttons; BYTE lt, rt; SHORT lx, ly, rx, ry; } xpad_t;
typedef struct { DWORD packet; xpad_t pad; } xstate_t;
typedef DWORD (WINAPI *PFN_XInputGetState)(DWORD, xstate_t *);

static int safe_boot_held(void) {
    if (GetAsyncKeyState(VK_SHIFT) & 0x8000) { ml_log("[loader] safe boot: Shift held"); return 1; }
    static const char *dlls[] = { "xinput1_4.dll", "xinput1_3.dll", "xinput9_1_0.dll" };
    PFN_XInputGetState get = NULL;
    const char *dll = "";
    for (unsigned d = 0; d < sizeof dlls / sizeof *dlls && !get; d++) {
        HMODULE x = LoadLibraryA(dlls[d]);
        if (x && (get = (PFN_XInputGetState)(void *)GetProcAddress(x, "XInputGetState"))) dll = dlls[d];
    }
    if (!get) return 0;
    // Wine / Proton find controllers on a background thread (the first calls may see none), and a pad's state
    // shows up with its next report: under Wine poll ≤ 600 ms, 300 ms of it after the first pad answers.
    HMODULE nt = GetModuleHandleA("ntdll.dll");
    int wine = nt && GetProcAddress(nt, "wine_get_version") != NULL;   // native XInput answers at once: one pass
    DWORD t0 = GetTickCount(), rc[4] = { 0 }, seen = 0;
    for (;;) {
        int any = 0;
        for (DWORD i = 0; i < 4; i++) {
            xstate_t st;
            rc[i] = get(i, &st);
            if (rc[i] == 0) {
                any = 1;
                if (st.pad.buttons & 0x0100) {   // XINPUT_GAMEPAD_LEFT_SHOULDER
                    ml_log("[loader] safe boot: L1 held on pad %lu (%s, %lu ms)", (unsigned long)i, dll, (unsigned long)(GetTickCount() - t0));
                    return 1;
                }
            }
        }
        // a pad's state arrives with its next report: once one is connected, watch it 300 ms more
        if (any && !seen) seen = GetTickCount();
        if (!wine || (seen && GetTickCount() - seen > 300) || GetTickCount() - t0 > 600) break;
        Sleep(20);
    }
    ml_log("[loader] safe boot: no L1 (%s; pads %lu %lu %lu %lu; %lu ms)", dll, (unsigned long)rc[0], (unsigned long)rc[1],
           (unsigned long)rc[2], (unsigned long)rc[3], (unsigned long)(GetTickCount() - t0));
    return 0;
}

// ── bring-up (first Direct3DCreate8, main thread) ────────────────────────────
static int g_up, g_known;

// Part 1: what must be known before anything is shown or loaded.  Returns 1 = the loader runs (not disabled, not safe boot).
static int bring_up_early(void) {
    g_up = 1;
    cfg_once();
    mem_init();
    g_known = edition_detect();
    ml_log("[loader] bring-up on thread %lu — edition %s (%s)", (unsigned long)GetCurrentThreadId(), edition_tag(),
           edition_packaging());
    if (!config_get_bool("enabled", 1)) { ml_log("[loader] enabled=0 — pure passthrough"); return 0; }
    bootui_open(1);                       // the loading screen, in the game's window (white until now)
    if (config_get_bool("safeboot", 1) && safe_boot_held()) {
        g_safe = 1;
        bootui_close();
        ml_log("[loader] safe boot — pure passthrough, no mods this run");
        return 0;
    }
    return 1;
}
// Part 2 (the window already has its final size: gfx_bringup ran): Lua, mods (+ their first-time setup screens), hooks.
static void bring_up(void) {
    DWORD t0 = GetTickCount();
    int known = g_known;
    bootui_status("Starting the mod loader\xe2\x80\xa6");
    if (lh_init() != 0) ml_log("[loader] Lua host down — Lua mods skipped, native still load");
    else exec_defer_fn(lh_core_services);   // mod.store from the first safepoint, mods or not
    int nn = 0, nl = 0;
    bootui_status("Checking mods\xe2\x80\xa6");
    scan_mods(&nn, &nl);
    bootui_status("Starting the game\xe2\x80\xa6");
    if (known) sym_verify();              // code hashes BEFORE any hook patches code (invariant 11)
    if (known) ls_bringup();              // lockstep=1: deterministic run (clock / threads / time / movie)
    bootui_mark("symbols verified");
    if (known) bgmloop_bringup();         // wine / Proton: BGM loops without a track-length gap (core/bgmloop.c)
    bootui_mark("music fix ready");       // (opens a DirectSound device: seconds when the audio server is slow to answer)
    if (known && exec_bringup()) {
        input_bringup();
        ml_log("[loader] executor armed — %d native + %d Lua mod(s) init on the first frame", nn, nl);
    } else {
        ml_log("[loader] executor NOT armed (%s) — running %d native + %d Lua mod(s) now, no on_frame",
               known ? "tick hook failed" : "unknown edition", nn, nl);
        exec_run_deferred_inline();
    }
    devserver_start();
    ml_log("[loader] bring-up done in %lu ms", (unsigned long)(GetTickCount() - t0));
}

// backend=d3d9: the system d3d9 (or `chain9=`, e.g. DXVK's) → our shim → d3d8to9 → an IDirect3D8.  NULL = not
// available (the caller falls back to the d3d8 passthrough).
IDirect3D8 *d3d8to9_create(void *d3d9);
int d3d8to9_have_d3dx(void);
typedef void *(WINAPI *PFN_Create9)(UINT);
static IDirect3D8 *create_d3d9_backend(void) {
    char path[MAX_PATH] = "";
    const char *chain = config_get_str("chain9", "");
    if (chain && *chain) {
        if (chain[1] == ':' || chain[0] == '\\') _snprintf(path, MAX_PATH, "%s", chain);
        else _snprintf(path, MAX_PATH, "%s%s", g_gamedir, chain);
    } else {
        UINT n = GetSystemDirectoryA(path, MAX_PATH);
        _snprintf(path + n, MAX_PATH - n, "\\d3d9.dll");
    }
    HMODULE m = LoadLibraryA(path);
    PFN_Create9 c9 = m ? (PFN_Create9)(void *)GetProcAddress(m, "Direct3DCreate9") : NULL;
    void *d9 = c9 ? c9(32 /* D3D_SDK_VERSION */) : NULL;
    ml_log("[d3d] backend d3d9: %s -> %p, Direct3DCreate9 -> %p", path, (void *)m, d9);
    if (!d9) return NULL;
    IDirect3D8 *d8 = d3d8to9_create(shim9_wrap_factory(d9));
    ml_log("[d3d] d3d8to9: d3dx9_43.dll %s", d3d8to9_have_d3dx() ? "loaded (shader assembly + CopyRects to sysmem)"
                                                            : "MISSING — vertex-shader paths (skinned meshes) and CopyRects into system memory fail");
    return d8;
}

__declspec(dllexport) IDirect3D8 *WINAPI Direct3DCreate8(UINT sdk) {
    if (!load_real()) return NULL;
    PFN_Create8 create = (PFN_Create8)(void *)GetProcAddress(g_real, "Direct3DCreate8");
    if (!create) { ml_log("[d3d] real Direct3DCreate8 missing"); return NULL; }
    int first = !g_up;
    if (first) bring_up_early();
    if (!config_get_bool("enabled", 1) || g_safe) return create(sdk);
    IDirect3D8 *real = NULL;
    const char *be = config_get_str("backend", "d3d9");
    if (_stricmp(be, "d3d8") != 0) {
        real = create_d3d9_backend();
        if (!real) ml_log("[d3d] backend d3d9 unavailable — falling back to the d3d8 passthrough");
    }
    int is9 = real != NULL;
    if (!real) real = create(sdk);
    ml_log("[d3d] Direct3DCreate8(%u) -> %p (backend d3d%d)", sdk, (void *)real, is9 ? 9 : 8);
    if (first) {
        // the window takes its final size first, so the loader's screens (loading, mod setup) are drawn at it
        gfx_window_bringup(is9);
        bootui_resized();
        bring_up();
        gfx_bringup_late();
        if (edition_known()) wide_install();
    }
    return d3dw_wrap_factory(real);
}

BOOL WINAPI DllMain(HINSTANCE h, DWORD reason, LPVOID reserved) {
    if (reason == DLL_PROCESS_ATTACH) {
        DisableThreadLibraryCalls(h);
        InitializeCriticalSection(&g_log_cs); g_log_cs_init = 1;
        GetModuleFileNameA(h, g_gamedir, MAX_PATH); g_gamedir[MAX_PATH - 1] = 0;
        char *bs = strrchr(g_gamedir, '\\');
        if (bs) bs[1] = 0; else g_gamedir[0] = 0;
        _snprintf(g_logpath, MAX_PATH, "%srml.log", g_gamedir);
        crashlog_init(g_logpath);
        bootui_attach();
        char host[MAX_PATH] = "";
        GetModuleFileNameA(NULL, host, MAX_PATH);
        ml_log("[loader] %s %s — attach host=%s packaging=%s pid=%lu", RML_ML_NAME, RML_ML_VERSION, host,
               edition_packaging(), (unsigned long)GetCurrentProcessId());
    } else if (reason == DLL_PROCESS_DETACH) {
        if (reserved == NULL) lh_shutdown();   // explicit FreeLibrary only (process exit: loader-lock unsafe)
        if (g_real && reserved == NULL) FreeLibrary(g_real);
    }
    return TRUE;
}
