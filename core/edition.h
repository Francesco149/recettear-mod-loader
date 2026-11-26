// core/edition.h — which Recettear build is hosting us.
//
// Two cheap answers at two times:
//   edition_packaging()  any time (DllMain ok): "steam" if the exe carries SteamStub's `.bind` section,
//                        else "unpacked".  Reads PE headers only (never .text: on the Steam exe it is
//                        still encrypted while imports resolve).
//   edition_detect()     at bring-up (first Direct3DCreate8: SteamStub has decrypted .text by then):
//                        FNV-1a-64 over the live .text, matched against the known table.  A miss leaves
//                        the loader up but every engine-VA feature off (DESIGN invariant 11).
#ifndef RML_EDITION_H
#define RML_EDITION_H

#ifdef __cplusplus
extern "C" {
#endif

const char *edition_packaging(void);   // "steam" | "unpacked"
int         edition_detect(void);      // hash .text once; 1 = known build
int         edition_known(void);       // result of edition_detect (0 before it ran)
const char *edition_tag(void);         // "en-1.108" | "unknown" | "pending" (before detect)

#ifdef __cplusplus
}
#endif

#endif
