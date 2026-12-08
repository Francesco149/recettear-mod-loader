// core/setup.h — first-time setup for mods (API 1.20; from sotes-mod-loader api 1.11): consent, progress, the
// "another game as the data source" check.
//
// A Lua mod that ships `setup.lua` beside its init.lua has a ONE-TIME setup step (typically: read assets from another
// game the user owns and convert them into the mod's data folder).  Before it ever runs the loader shows a security
// warning naming the mod and what it says it will do; only on "Yes" does setup.lua run (behind a progress window), and
// only when it succeeds is the mod's init.lua deferred as usual.  The result is recorded in
// <game>\mod_data\<mod>\setup.state, so the step runs once per `[setup] version`.
//
// Recettear has no loader thread: bring-up runs on the game's MAIN thread inside its first Direct3DCreate8 (the window
// exists, no device yet).  setup_mod() therefore runs synchronously there, during the mods scan — the game simply
// waits; the consent / progress / failure screens are drawn in the game's own window (core/bootui.h; mouse, keyboard, pad).
#ifndef RML_SETUP_H
#define RML_SETUP_H

#ifdef __cplusplus
extern "C" {
#endif

struct lua_State;

// Bring-up (main thread), per Lua mod, before its init is deferred.  Returns 1 = load the mod (no setup step, or it
// is done / just completed), 0 = skip the mod this session (source game missing, declined, failed).
int  setup_mod(const char *name, const char *dir);

// <game>\mod_data\<name>\ (trailing '\'); not created here.
void setup_data_dir(const char *name, char *out, unsigned n);
// 1 when <name>'s recorded setup state matches its mod.toml [setup] version (or it has no setup.lua).
int  setup_is_done(const char *name, const char *dir);
// 1 while a setup.lua runs (mod tables built then leave out what would arm hooks before bring-up ends: mod.store).
int  setup_running(void);

// mod.setup = { progress(frac[, text]), version, done, needed, running, source }  (pushed onto the Lua stack)
void setup_push_lua(struct lua_State *L, const char *name, const char *dir);

#ifdef __cplusplus
}
#endif
#endif
