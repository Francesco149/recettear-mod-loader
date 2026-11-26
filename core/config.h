// core/config.h — the loader config + per-mod config values.
//
// TWO tiny key=value files beside the exe (both hand-editable; the launcher writes them):
//   - rml_loader.cfg — the LOADER's own settings (ddraw, ui, keepactive, ...).  Read-only here;
//     hand-commented, so we never rewrite it.
//   - rml_mods.cfg  — per-mod config VALUES, keys namespaced "<modid>.<setting>".  Machine-managed
//     (mod.config.set + the launcher rewrite it freely), so it carries no comments.  The SCHEMA
//     (types/defaults/labels) lives in each mod's `mod.toml [config]`, not here.
#ifndef RML_CONFIG_H
#define RML_CONFIG_H

void config_load(const char *gamedir);          // read <gamedir>{rml_loader,rml_mods}.cfg (missing = defaults)
int  config_get_int(const char *key, int def);  // rml_loader.cfg: parsed int, or def if absent/unparseable
int  config_get_bool(const char *key, int def); // rml_loader.cfg: 1/0 OR true/false/on/yes/off/no, or def
const char *config_get_str(const char *key, const char *def);  // rml_loader.cfg: raw string, or def

// Per-mod values (rml_mods.cfg).  `nskey` is the namespaced "<modid>.<setting>".
const char *config_mod_get(const char *nskey);                  // stored value, or NULL if unset
void        config_mod_set(const char *nskey, const char *val); // set/replace in memory + mark dirty (no write)
int         config_mod_flush(int force);                        // debounced write: dirty && (force || idle) -> rewrite

#endif
