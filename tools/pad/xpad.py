#!/usr/bin/env python3
"""xpad.py — a virtual Xbox 360 pad (uinput, evdev) for tests under wine / Proton.

Wine's winebus (SDL) maps it as XInput pad 0 and as a DirectInput joystick with buttons
A B X Y LB RB Back Start L3 R3 = 0..9 — the same order Steam Input's virtual pad gets on the Deck.

  tools/pad/xpad.py serve FIFO        # creates the pad, then reads commands from FIFO (one per line) until `quit`
  echo 'press START 300' > FIFO       # hold a button N ms
  echo 'hold LB' > FIFO / 'release LB'
  echo 'axis RX 32767' > FIFO         # LX LY RX RY: -32768..32767 (evdev Y = down +); LT RT: 0..255; HX HY (d-pad) -1..1
  echo 'quit' > FIFO

Needs write access to /dev/uinput (group `input` on maximus).  Create the pad BEFORE the game starts: retail
enumerates DirectInput joysticks once, at init.  Not for the Deck's Game Mode session: a fake pad there is an
external controller to Steam (docs/STEAMDECK.md traps) — use it for a one-off test and quit it.
"""
import os
import sys
import time

from evdev import AbsInfo, UInput, ecodes as e

BTN = {"A": e.BTN_SOUTH, "B": e.BTN_EAST, "X": e.BTN_NORTH, "Y": e.BTN_WEST, "LB": e.BTN_TL, "RB": e.BTN_TR,
       "BACK": e.BTN_SELECT, "START": e.BTN_START, "GUIDE": e.BTN_MODE, "L3": e.BTN_THUMBL, "R3": e.BTN_THUMBR}
AXIS = {"LX": e.ABS_X, "LY": e.ABS_Y, "RX": e.ABS_RX, "RY": e.ABS_RY, "LT": e.ABS_Z, "RT": e.ABS_RZ,
        "HX": e.ABS_HAT0X, "HY": e.ABS_HAT0Y}


def make():
    stick = AbsInfo(0, -32768, 32767, 16, 128, 0)
    trig = AbsInfo(0, 0, 255, 0, 0, 0)
    hat = AbsInfo(0, -1, 1, 0, 0, 0)
    caps = {e.EV_KEY: sorted(BTN.values()),
            e.EV_ABS: [(e.ABS_X, stick), (e.ABS_Y, stick), (e.ABS_RX, stick), (e.ABS_RY, stick),
                       (e.ABS_Z, trig), (e.ABS_RZ, trig), (e.ABS_HAT0X, hat), (e.ABS_HAT0Y, hat)]}
    return UInput(caps, name="Microsoft X-Box 360 pad", vendor=0x045E, product=0x028E, version=0x110, bustype=e.BUS_USB)


def run(pad, line):
    w = line.split()
    if not w:
        return True
    cmd = w[0].lower()
    if cmd == "quit":
        return False
    if cmd in ("press", "hold", "release"):
        b = BTN[w[1].upper()]
        if cmd != "release":
            pad.write(e.EV_KEY, b, 1); pad.syn()
        if cmd == "press":
            time.sleep(int(w[2]) / 1000 if len(w) > 2 else 0.2)
        if cmd != "hold":
            pad.write(e.EV_KEY, b, 0); pad.syn()
    elif cmd == "axis":
        pad.write(e.EV_ABS, AXIS[w[1].upper()], int(w[2])); pad.syn()
    else:
        print(f"xpad: unknown command {line!r}", file=sys.stderr)
    return True


def main():
    if len(sys.argv) != 3 or sys.argv[1] != "serve":
        sys.exit(__doc__)
    fifo = sys.argv[2]
    if not os.path.exists(fifo):
        os.mkfifo(fifo)
    with make() as pad:
        print(f"xpad: {pad.device.path} up, reading {fifo}", flush=True)
        alive = True
        while alive:
            with open(fifo) as f:   # reopens after each writer closes
                for line in f:
                    if not run(pad, line):
                        alive = False
                        break
    os.unlink(fifo)


if __name__ == "__main__":
    main()
