#!/usr/bin/env python3
"""sheet.py — contact sheet of screenshots (bmp/png) with a label under each: for looking at many scenes at once.

  tools/sheet.py OUT.png IMG... [--cols 3] [--width 640]
"""
import argparse, os
from PIL import Image, ImageDraw


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("out")
    ap.add_argument("imgs", nargs="+")
    ap.add_argument("--cols", type=int, default=3)
    ap.add_argument("--width", type=int, default=640, help="each cell's width")
    a = ap.parse_args()
    ims = [(p, Image.open(p).convert("RGB")) for p in a.imgs]
    w = a.width
    h = max(int(im.height * w / im.width) for _, im in ims)
    lab = 18
    rows = (len(ims) + a.cols - 1) // a.cols
    sheet = Image.new("RGB", (a.cols * w, rows * (h + lab)), (40, 40, 40))
    d = ImageDraw.Draw(sheet)
    for i, (p, im) in enumerate(ims):
        x, y = (i % a.cols) * w, (i // a.cols) * (h + lab)
        t = im.resize((w, int(im.height * w / im.width)), Image.LANCZOS)
        sheet.paste(t, (x, y))
        name = os.path.basename(os.path.dirname(os.path.dirname(os.path.dirname(p)))) + "/" + os.path.basename(p)
        d.text((x + 4, y + h + 3), name, fill=(230, 230, 230))
    sheet.save(a.out)
    print(a.out, sheet.size)


if __name__ == "__main__":
    main()
