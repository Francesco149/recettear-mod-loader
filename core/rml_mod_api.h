// core/rml_mod_api.h — the STABLE C ABI a native mod (mods\<name>.dll) links against.
// Forked from sotes-mod-loader's oss_mod_api.h (Oss* -> Rml*); the early-boot ABI is dropped: the
// loader comes up inside the game's first Direct3DCreate8, after SteamStub has decrypted .text.
//
// A native mod is a plain DLL that exports:
//   __declspec(dllexport) int RmlModInit(const RmlApi *api);
// The loader calls it ONCE on the engine (main) thread at the first safepoint — after the
// DLL's DllMain, exactly like a Lua mod's init.lua — handing it this vtable of loader
// services.  The mod registers hooks / per-frame / one-shot callbacks and reads/writes
// memory through `api`; native and Lua mods share the SAME hook + executor registries, so
// they interleave safely.  Return 0 on success (non-zero => the loader logs the failure).
//
// STABILITY: `abi_version` + `struct_size` make this forward-compatible — new fields are
// only ever APPENDED.  A mod built against an older header sees a struct at least as large
// as it expects; a mod using a newer field guards on `struct_size`.  This one header is the
// whole contract (copy it beside a native mod's source; no other loader header is needed).
#ifndef RML_MOD_API_H
#define RML_MOD_API_H

#include <stdint.h>
#include <stddef.h>

#define RML_ABI_VERSION   1
#define RML_MOD_INIT_NAME "RmlModInit"

// Registers captured at a Tier-1 hook target's ENTRY (see hook_entry).  Read stack args via
// mem_read of (esp + 4 + 4*i); ecx is the __thiscall `this`.  Observe only — a Tier-1 hook
// cannot modify args or block (that is a Lua Tier-2 mod.hook.typed; native typed is a later
// ABI addition).
typedef struct RmlHookCtx {
    uint32_t ecx, edx, eax;   // GP registers at entry
    uint32_t esp;             // caller's stack pointer (return addr at [esp], args above)
    uint32_t ret;             // return address (= *(uint32_t*)esp)
    uint32_t va;              // the hooked target VA
} RmlHookCtx;
// hook_remove also removes callsite_add handles (shared handle space).

typedef void (*RmlJobFn)(void *user);                              // main_enqueue / on_frame
typedef void (*RmlHookEntryFn)(const RmlHookCtx *ctx, void *user); // hook_entry observer

typedef struct RmlApi {
    uint32_t abi_version;   // == RML_ABI_VERSION at load (a mod may refuse a mismatch)
    uint32_t struct_size;   // == sizeof(RmlApi); fields are append-only — check before a newer field

    // ── logging (-> rml.log) ────────────────────────────────────────
    void (*log)(const char *msg);

    // ── guarded memory (VirtualQuery-checked; never faults) ───────────────────
    int  (*mem_readable)(const void *p, size_t n);            // 1 iff [p,p+n) readable
    int  (*mem_writable)(const void *p, size_t n);            // 1 iff [p,p+n) writable
    int  (*mem_read)(const void *src, void *dst, size_t n);   // guarded copy in;  0 = bad addr
    int  (*mem_write)(void *dst, const void *src, size_t n);  // guarded copy out; 0 = bad addr
    uintptr_t (*mem_base)(void);                              // running exe base
    uintptr_t (*mem_reloc)(uintptr_t va);                     // ImageBase-relative VA -> live addr
    uintptr_t (*mem_scan)(const char *pattern);               // AOB over the exe image; 0 = miss

    // ── main-thread execution (engine calls inside are safe by construction) ───
    void (*main_enqueue)(RmlJobFn fn, void *user);            // run fn(user) once at the next safepoint
    void (*on_frame)(RmlJobFn fn, void *user);                // run fn(user) every frame

    // ── Tier-1 hooks (entry observers; multi-mod chain; shared with Lua mods) ──
    int  (*hook_entry)(uintptr_t va, RmlHookEntryFn fn, void *user);  // -> handle (0 = fail)
    void (*hook_remove)(int handle);

    // ── appended in API 1.1 (S2) — check struct_size >= offsetof(RmlApi, <field>) + sizeof(void*) ──
    void (*on_tick)(RmlJobFn fn, void *user);                  // after each sim_a (game tick, 60 Hz × (speed+1))
    void (*on_render_post)(RmlJobFn fn, void *user);           // after each render (pre = on_frame)
    void (*on_present)(RmlJobFn fn, void *user);               // before each Present
    // call-site redirection (one E8 rel32 → a per-site thunk): pre returns 1 to skip the call (then set
    // regs[7] = eax); regs are pushad order {edi, esi, ebp, esp, ebx, edx, ecx, eax}, writable.
    int  (*callsite_add)(uintptr_t site, int (*pre)(uint32_t *regs, void *user),
                         void (*post)(uint32_t *regs, void *user), void *user);   // -> handle (0 = fail)
    int  (*calls_to)(uintptr_t target, uintptr_t *out, int max);  // direct E8 sites in .text -> count
    uint32_t (*sym_va)(const char *name);                      // mod.sym.va (0 = unknown / unverified)
    uint16_t (*input_pad)(void);                               // the last poll's real pad mask
    void (*input_consume)(uint16_t bits);                      // next poll only
    void (*input_inject)(uint16_t bits);                       // next poll only
} RmlApi;

// The entry a native mod exports (resolved by name RML_MOD_INIT_NAME).
typedef int (*RmlModInitFn)(const RmlApi *api);

#endif
