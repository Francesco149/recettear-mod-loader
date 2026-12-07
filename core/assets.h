// core/assets.h — the asset layer: texture → path (S4), load-time recolour + reload-by-path (S8); replace (S9).
//
// Retail's UI / sprite loader 0x47193c(group, slot, path, w, h) is the loader's own hook (MinHook detour,
// any thread — asset loads run on worker threads): after it returns, slot[0] holds the texture, which is the
// pointer the game later hands to SetTexture.  Mods use this API, not a hook of their own on 0x47193c.
// Transforms: the file bytes 0x47193c hands to D3DX (0x4cd30e, hooked; the path rides in a TLS slot) are decoded
// (core/imgfile.h), recoloured by the mods' sets (core/recolor.h) and re-encoded — in C, on the loading thread
// (Lua can't run there).  No set active for a path ⇒ D3DX gets the original bytes.
// Reload: retail's own free (0x4718d2: release + unregister) then its loader again, for the same slot.
#ifndef RML_ASSETS_H
#define RML_ASSETS_H

#ifdef __cplusplus
extern "C" {
#endif

void        assets_install(void);           // bring-up (known edition only)
const char *assets_path(const void *tex);   // the path a UI texture was loaded from (lower case, '/'), or NULL
void        assets_forget(const void *tex); // a new texture was created at this address: drop the old path
unsigned    assets_count(void);             // textures seen
int        *assets_slot(const char *path);  // the retail slot {texture, w, h} last loaded from path, if it still holds it
int         assets_reload(const char *glob);// re-run retail's loader for resident slots matching glob (main thread)
const char *assets_hd_dir(void);            // mod.assets.hd's folder ("" = none), ends in '\\'
struct lua_State;
void        assets_push_lua(struct lua_State *L);   // the mod.assets table

#ifdef __cplusplus
}
#endif
#endif
