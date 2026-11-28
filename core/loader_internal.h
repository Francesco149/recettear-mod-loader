// core/loader_internal.h — shared decls across the loader host TUs.
//
// The loader host is the proxy d3d8.dll: the game imports d3d8.dll directly, so Windows loads THIS
// in its place.  We forward Direct3D to the system d3d8.dll (or a chained one), and bring the loader
// up inside the game's first Direct3DCreate8 (main thread, .text decrypted, window exists).
#ifndef RML_LOADER_INTERNAL_H
#define RML_LOADER_INTERNAL_H

#include <windows.h>

#define RML_ML_NAME    "Recettear Mod Loader"
#define RML_ML_VERSION "0.1.0"           // loader host version (mod.loader_version)

// The mod API version — the loader<->mod contract, MAJOR.MINOR, independent of the host version.
// MAJOR bumps on a breaking change; MINOR on an additive one.  A mod declares what it needs in
// mod.toml `[loader] api = "MAJ.MIN"` (absent = "1.0").  Native mods: RML_ABI_VERSION (rml_mod_api.h).
#define RML_API_VERSION "1.14"
#define RML_API_MAJOR   1
#define RML_API_MINOR   14  // keep in step with RML_API_VERSION

#ifdef __cplusplus
extern "C" {
#endif

// crash-resilient flush-to-file log (append + close each line), shared by every TU.
void ml_log(const char *fmt, ...);

// the game dir (= our own dir; we sit beside the exe as d3d8.dll), trailing '\'.
extern char g_gamedir[MAX_PATH];

#ifdef __cplusplus
}
#endif

#endif
