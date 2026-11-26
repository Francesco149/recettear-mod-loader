// core/callsite.h — call-site redirection: hook ONE `E8 rel32` call instead of the callee's entry.
//
// Recettear's engine has many functions with exactly one direct caller (the clock 0x47be2f, the
// input poll 0x47b73c, sim_a 0x4536cb, render 0x4547ab — rhost's technique, openrecet
// docs/findings/in-process-retail-host.md §1).  Rewriting that one call's rel32 to a generated
// per-site thunk hooks exactly that use, leaves the function's own bytes untouched (no trampoline,
// no MinHook), and lets a `pre` skip the call entirely (replace).
//
// Thunk (per site):  pop [ret]; pushad; pre(rec, regs); popad; [call orig unless rec->skip];
//                    pushad; post(rec, regs); popad; push [ret]; ret
// The callee sees the caller's exact stack (its args at [esp+4]) and registers (ecx/edx/ebx/ebp…,
// __usercall-safe).  A pre/post may rewrite any register in `regs` (pushad order); a post rewriting
// regs[RML_R_EAX] changes the return value.  `skip` is only valid for cdecl / no-stack-arg callees
// (a skipped stdcall callee would leave its args on the stack).  Not reentrant per site (one return
// slot) — fine for the single-caller main-loop sites it exists for.  Engine thread only: a callback
// on another thread is skipped (the call still happens).
//
// Lua:
//   mod.hook.callsite(site_va, { pre = fn(ctx), post = fn(ctx) })  -> handle
//       ctx = { eax, ecx, edx, ebx, esp, ebp, esi, edi, site, target, skip = false }; writes to the
//       register fields / skip are copied back (skip: pre only)
//   mod.hook.calls_to(target_va) -> { site_va, ... }   (direct E8 sites in .text)
//   mod.hook.remove(handle)                            (shared handle space with mod.hook.*)
#ifndef RML_CALLSITE_H
#define RML_CALLSITE_H

#include <stdint.h>
struct lua_State;

enum { RML_R_EDI, RML_R_ESI, RML_R_EBP, RML_R_ESP, RML_R_EBX, RML_R_EDX, RML_R_ECX, RML_R_EAX };

// C callbacks.  pre returns 1 to skip the original call (then set regs[RML_R_EAX] = the result).
typedef int  (*cs_pre_fn)(uint32_t *regs, void *user);
typedef void (*cs_post_fn)(uint32_t *regs, void *user);

int  cs_find_calls(uintptr_t target, uintptr_t *out, int max);   // direct E8 sites in .text -> count
uintptr_t cs_unique_site(uintptr_t target);                       // the one site, or 0 (none / several)

// Register a C pre/post on a site (creates the redirect on first use).  -> handle (0 = fail).
// prio: lower runs first in pre (and last in post); loader services use <0, mods 0.
int  cs_add_c(uintptr_t site, cs_pre_fn pre, cs_post_fn post, void *user, int prio);
void cs_remove(int handle);
int  cs_is_handle(int handle);

void cs_install_lua(struct lua_State *L, int hook_table_idx);    // adds callsite / calls_to to `hook`

#endif
