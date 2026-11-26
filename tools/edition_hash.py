#!/usr/bin/env python3
"""edition_hash.py EXE — FNV-1a-64 over .text (VirtualSize), the value core/edition.c matches at bring-up.

Run it on the Steamless-unpacked exe (the Steam exe's .text is encrypted on disk; decrypted in memory it is
the same bytes)."""
import struct, sys

def text_fnv(path):
    b = open(path, "rb").read()
    pe = struct.unpack_from("<I", b, 0x3C)[0]
    nsec, opt = struct.unpack_from("<H", b, pe + 6)[0], struct.unpack_from("<H", b, pe + 20)[0]
    for i in range(nsec):
        o = pe + 24 + opt + 40 * i
        if b[o:o + 8].rstrip(b"\0") == b".text":
            vs, va, rs, ro = struct.unpack_from("<IIII", b, o + 8)
            data = b[ro:ro + min(vs, rs)] + b"\0" * max(0, vs - rs)
            h = 0xCBF29CE484222325
            for c in data:
                h = ((h ^ c) * 0x100000001B3) & 0xFFFFFFFFFFFFFFFF
            return h, vs
    raise SystemExit("no .text")

if __name__ == "__main__":
    h, n = text_fnv(sys.argv[1])
    print(f"0x{h:016x} size=0x{n:x}")
