// core/assets.h — the asset layer (seed: S4 needs texture → path; S8/S9 add replace / transform / reload).
//
// Retail's UI / sprite loader 0x47193c(colorkey, slot, path, w, h) is the loader's own hook (MinHook detour,
// any thread — asset loads run on worker threads): after it returns, slot[0] holds the texture, which is the
// pointer the game later hands to SetTexture.  Mods use this API, not a hook of their own on 0x47193c.
#ifndef RML_ASSETS_H
#define RML_ASSETS_H

#ifdef __cplusplus
extern "C" {
#endif

void        assets_install(void);           // bring-up (known edition only)
const char *assets_path(const void *tex);   // the path a UI texture was loaded from (lower case, '/'), or NULL
unsigned    assets_count(void);             // textures seen
int        *assets_slot(const char *path);  // the retail slot {texture, w, h} last loaded from path, if it still holds it

#ifdef __cplusplus
}
#endif
#endif
