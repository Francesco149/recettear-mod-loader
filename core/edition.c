// core/edition.c — which Recettear build is hosting us.  See edition.h.
//
// The Steam exe (SteamStub) and the Steamless-unpacked exe have the same .text once decrypted, so
// one hash covers both; `.bind` tells them apart.  Known hashes: tools/edition_hash.py <exe> prints
// the value for a file on disk (same FNV-1a-64 over .text VirtualSize).
#include "edition.h"
#include "loader_internal.h"
#include "mem.h"

#include <stdint.h>
#include <string.h>

static const struct { uint64_t text_fnv; uint32_t text_size; const char *tag; } KNOWN[] = {
    // RECETTEAR Ver 1.108 (Steam EN) — unpacked sha256 ab7d1d95…7c27d; tools/edition_hash.py
    { 0x98856b6d1a8fcfccULL, 0x11358e, "en-1.108" },
};

static int         g_detected;   // 0 = not yet, 1 = ran
static const char *g_tag = "pending";
static int         g_known;

static IMAGE_SECTION_HEADER *find_section(const char *name) {
    uint8_t *base = (uint8_t *)GetModuleHandleA(NULL);
    IMAGE_DOS_HEADER *dos = (IMAGE_DOS_HEADER *)base;
    if (dos->e_magic != IMAGE_DOS_SIGNATURE) return NULL;
    IMAGE_NT_HEADERS32 *nt = (IMAGE_NT_HEADERS32 *)(base + dos->e_lfanew);
    if (nt->Signature != IMAGE_NT_SIGNATURE) return NULL;
    IMAGE_SECTION_HEADER *s = IMAGE_FIRST_SECTION(nt);
    for (int i = 0; i < nt->FileHeader.NumberOfSections; i++)
        if (!strncmp((const char *)s[i].Name, name, 8)) return &s[i];
    return NULL;
}

const char *edition_packaging(void) { return find_section(".bind") ? "steam" : "unpacked"; }

int edition_detect(void) {
    if (g_detected) return g_known;
    g_detected = 1;
    IMAGE_SECTION_HEADER *t = find_section(".text");
    if (!t) { g_tag = "unknown"; ml_log("[edition] no .text section"); return 0; }
    const uint8_t *p = (const uint8_t *)GetModuleHandleA(NULL) + t->VirtualAddress;
    uint32_t n = t->Misc.VirtualSize;
    if (!mem_readable(p, n)) { g_tag = "unknown"; ml_log("[edition] .text unreadable"); return 0; }
    uint64_t h = 0xcbf29ce484222325ULL;
    for (uint32_t i = 0; i < n; i++) { h ^= p[i]; h *= 0x100000001b3ULL; }
    for (unsigned i = 0; i < sizeof KNOWN / sizeof KNOWN[0]; i++) {
        if (h == KNOWN[i].text_fnv && n == KNOWN[i].text_size) { g_tag = KNOWN[i].tag; g_known = 1; break; }
    }
    if (!g_known) g_tag = "unknown";
    ml_log("[edition] .text fnv64=%08lx%08lx size=0x%lx -> %s (%s)", (unsigned long)(h >> 32), (unsigned long)h,
           (unsigned long)n, g_tag, edition_packaging());
    return g_known;
}

int         edition_known(void) { return g_known; }
const char *edition_tag(void)   { return g_tag; }
