#!/usr/bin/env python3
"""interp_scan.py DIR [--thr 40] [--sheet OUT.png] — tests/mods/interp_scan's pictures: for each frame F, pixels where
the α 0.5 replay is far from BOTH real F-1 and real F (and from anything between them) = a replay artifact.  Prints
the worst frames with the artifact's bounding box; --sheet writes real F-1 | a05 F | real F crops of the worst 8."""
import argparse, glob, os, re
import numpy as np
from PIL import Image

ap = argparse.ArgumentParser(); ap.add_argument("dir"); ap.add_argument("--thr", type=int, default=40); ap.add_argument("--sheet")
a = ap.parse_args()
fr = sorted(int(re.search(r"real_(\d+)", f).group(1)) for f in glob.glob(os.path.join(a.dir, "real_*.bmp")))
L = lambda k, F: np.asarray(Image.open(os.path.join(a.dir, f"{k}_{F:06d}.bmp")).convert("RGB")).astype(np.int16)
rows = []
for F in fr:
    if F - 1 not in fr or not os.path.exists(os.path.join(a.dir, f"a05_{F:06d}.bmp")): continue
    p, c, r = L("real", F - 1), L("real", F), L("a05", F)
    lo, hi = np.minimum(p, c) - a.thr, np.maximum(p, c) + a.thr
    bad = ((r < lo) | (r > hi)).any(axis=2)
    n = int(bad.sum())
    if n:
        ys, xs = np.nonzero(bad)
        rows.append((n, F, (int(xs.min()), int(ys.min()), int(xs.max()) + 1, int(ys.max()) + 1)))
rows.sort(reverse=True)
print(f"{len(fr)} frames, {len(rows)} with out-of-range pixels (thr {a.thr})")
for n, F, b in rows[:25]: print(f"  frame {F}: {n} px, box {b}")
if a.sheet and rows:
    tiles = []
    for n, F, b in rows[:8]:
        cx, cy = (b[0] + b[2]) // 2, (b[1] + b[3]) // 2
        box = (max(0, cx - 80), max(0, cy - 80), max(0, cx - 80) + 160, max(0, cy - 80) + 160)
        row = [Image.open(os.path.join(a.dir, f"{k}_{f:06d}.bmp")).convert("RGB").crop(box).resize((320, 320), Image.NEAREST)
               for k, f in (("real", F - 1), ("a05", F), ("real", F))]
        tiles.append(row)
    s = Image.new("RGB", (960, 320 * len(tiles)))
    for i, row in enumerate(tiles):
        for j, im in enumerate(row): s.paste(im, (j * 320, i * 320))
    s.save(a.sheet)
