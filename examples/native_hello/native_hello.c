// examples/native_hello/native_hello.c — a NATIVE mod (compiles to native_hello.dll).
//
// Uses the RmlModInit C ABI (rml_mod_api.h): logs, reads memory, registers a Tier-1 observer on the
// input poll 0x47b73c (ENGINE-MAP "Main loop": called when >= 16.67 ms elapsed, so ~once per frame)
// and runs per frame — in the same registries as Lua mods.  Observe-only: the game is unaffected.
//
//   Build:   nix develop --command make -C examples/native_hello
//   Run:     tools/rml up R --mods native_hello

#include "rml_mod_api.h"
#include <windows.h>
#include <stdio.h>
#include <stddef.h>

#define HAS(api, field) ((api)->struct_size >= offsetof(RmlApi, field) + sizeof((api)->field))

static const RmlApi *g_api;
static int g_hits, g_frames, g_hook, g_removed, g_ticks, g_site_posts;

static void per_tick(void *user) { (void)user; g_ticks++; }
static void site_post(uint32_t *regs, void *user) { (void)regs; (void)user; g_site_posts++; }

static void poll_hook(const RmlHookCtx *ctx, void *user) {
    (void)ctx; (void)user;
    g_hits++;
}

static void per_frame(void *user) {
    (void)user;
    if (++g_frames % 300 != 0) return;
    uint32_t pad = 0;
    g_api->mem_read((const void *)g_api->mem_reloc(0x73dddd0), &pad, 4);   // pad mask (ENGINE-MAP "Input")
    char b[128];
    _snprintf(b, sizeof b, "native_hello: [frame %d] poll hits=%d ticks=%d site posts=%d pad=0x%04x", g_frames, g_hits,
              g_ticks, g_site_posts, pad & 0xffff);
    g_api->log(b);
    if (!g_removed && g_frames >= 900) {
        g_api->hook_remove(g_hook); g_removed = 1;
        g_api->log("native_hello: removed the hook -> hits stop climbing");
    }
}

// Called ONCE on the engine thread at the first frame.
__declspec(dllexport) int RmlModInit(const RmlApi *api) {
    g_api = api;
    if (api->abi_version != RML_ABI_VERSION) { api->log("native_hello: ABI version mismatch — not loading"); return 1; }
    g_hook = api->hook_entry(api->mem_reloc(0x47b73c), poll_hook, NULL);
    api->on_frame(per_frame, NULL);
    if (HAS(api, input_inject)) {   // API 1.1: on_tick + a call-site hook on the poll's one caller
        uintptr_t site;
        api->on_tick(per_tick, NULL);
        if (api->calls_to(api->sym_va("input_poll"), &site, 1) == 1) api->callsite_add(site, NULL, site_post, NULL);
    }
    char b[96];
    _snprintf(b, sizeof b, "native_hello: armed (input poll @ 0x47b73c, handle=%d)", g_hook);
    api->log(b);
    return 0;
}

BOOL WINAPI DllMain(HINSTANCE h, DWORD reason, LPVOID r) { (void)h; (void)reason; (void)r; return TRUE; }
