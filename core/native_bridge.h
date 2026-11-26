// core/native_bridge.h — the native-mod C ABI bridge (P4).
//
// Fills one RmlApi vtable (rml_mod_api.h) from the loader's internal services (mem / executor
// / hooks) and hands it to each native mod's RmlModInit.  So a mods\<name>.dll registers into
// the SAME hook + executor registries as Lua mods and the two interleave safely.
#ifndef RML_NATIVE_BRIDGE_H
#define RML_NATIVE_BRIDGE_H

#include "rml_mod_api.h"

const RmlApi *rml_api(void);   // the shared ABI vtable (const singleton) passed to RmlModInit

#endif
