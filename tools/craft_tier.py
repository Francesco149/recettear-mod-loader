#!/usr/bin/env python3
"""tools/craft_tier.py R TIER OUT.dat [--slot 19] — a save whose shop went through retail's own expansion re-layout.

No played save reaches the second expansion; this makes one from a live run (any save, in the house):
  1. in run R: set the working bank's shop tier (dword 0xb378) and call retail's re-layout 0x4864fd(bank) (tables,
     table count, default origins, every display item back to storage), then dump the working bank (bank_dump.txt);
  2. copy the run's save.dat with that bank written into --slot (default 19 = the probe saves' Continue slot) and
     its checksum (dword 0xb7f1 = sum of dwords [0, 0xb7f0)) restamped.
Crafted state: retail produced every value, but no player did. Never commit the output (a save blob).
"""
import argparse, json, os, struct, subprocess, sys

HERE = os.path.dirname(os.path.abspath(__file__))
RUNS = os.environ.get('RML_HOME', '/mnt/ephemeral/recettear-mod-loader') + '/runs'
LUA = ('local b = 0x44e3798 + mod.mem.read_i32(0x438b1e0) * 0x2dfc8 '
       'mod.mem.write_i32(b + 4 * 0xb378, %d) require("ffi").cast("void (__cdecl *)(int)", 0x4864fd)(b) '
       'local t = {} for i = 0, 0x2dfc8 / 4 - 1 do t[#t + 1] = string.format("%%08x", bit.band(mod.mem.read_i32(b + 4 * i) or 0, 0xffffffff)) end '
       'local f = io.open("bank_dump.txt", "w") f:write(table.concat(t, "\\n")) f:close() return #t')

def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('run'); ap.add_argument('tier', type=int); ap.add_argument('out')
    ap.add_argument('--slot', type=int, default=19)
    a = ap.parse_args()
    r = subprocess.run([os.path.join(HERE, 'rml'), 'lua', a.run, LUA % a.tier], capture_output=True, text=True)
    if r.returncode != 0 or '47090' not in r.stdout:
        sys.exit('re-layout / dump failed: ' + r.stdout + r.stderr)
    run = os.path.join(RUNS, a.run)
    buf = bytearray(open(os.path.join(run, 'save.dat'), 'rb').read())
    dw = [int(x, 16) & 0xffffffff for x in open(os.path.join(run, 'bank_dump.txt')).read().split()]
    bank = bytearray(struct.pack('<%dI' % len(dw), *dw))
    struct.pack_into('<I', bank, 0xb7f1 * 4, sum(struct.unpack_from('<%dI' % 0xb7f0, bank, 0)) & 0xffffffff)
    base = 0x0b10 + a.slot * 0x2dfc8
    buf[base:base + len(bank)] = bank
    open(a.out, 'wb').write(buf)
    print(f'{a.out}: slot {a.slot}, tier {a.tier}')

if __name__ == '__main__':
    main()
