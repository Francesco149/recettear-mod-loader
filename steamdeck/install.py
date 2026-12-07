#!/usr/bin/env python3
"""Recettear Mod Loader — Steam Deck / Linux (Steam + Proton) installer.

The easier way: the Linux launcher (`RecettearModLauncher` in the release; double-click, Install) — it also adds a
Game Mode entry to switch mods or play stock.  This script is the no-launcher alternative.
Tested on Proton Experimental 11.0 (experimental-11.0-20261203b); see docs/STEAMDECK.md "Recommended Proton".

Run it on the Deck (Desktop Mode → Konsole), with the game closed:

    python3 install.py                      # loader + the display mod (16:10 widescreen on the Deck)
    python3 install.py --mods display,wardrobe,free-camera
    python3 install.py --all                # every mod in the registry
    python3 install.py status
    python3 install.py uninstall [--purge]  # --purge also removes mods, settings and the log (never your saves)

What it does (nothing outside the game folder and its Proton prefix is touched):
  1. finds Recettear in every Steam library (internal drive, SD card) from Steam's libraryfolders.vdf;
  2. puts the loader (d3d8.dll) beside recettear.exe: the d3d8.dll next to this script (release bundle), else the one
     in the latest GitHub release; the game exe is never modified;
  3. installs the chosen mods from the recettear-mods registry (every file sha256-checked) and records them in
     rml_installed.json, the same manifest the Windows launcher keeps;
  4. writes Deck defaults to rml_loader.cfg if there is none (borderless at the screen's size, widescreen, low-refresh
     pacing + power saver on);
  5. tells Proton to load the game folder's d3d8.dll (a per-exe DLL override in the game's Proton prefix, like the
     ones Proton ships for other games) — no launch options needed.  The prefix exists after the game ran once.

Standard library only (SteamOS ships python3).  Source: https://github.com/Francesco149/recettear-mod-loader
"""
import argparse
import hashlib
import io
import json
import os
import re
import shutil
import subprocess
import sys
import urllib.request
import zipfile

APPID = "70400"
EXE = "recettear.exe"
REPO = "Francesco149/recettear-mod-loader"
REGISTRY = "https://raw.githubusercontent.com/Francesco149/recettear-mods/master/registry.json"
DEFAULT_MODS = ["display", "wardrobe", "free-camera", "first-person", "unlock-menu", "rebalance",  # rebalance: QoL on, balance off
                "wide-backgrounds", "hd-textures", "summoners"]  # hd: sprites untouched; summoners: off without Fortune Summoners
MARKER = b"rml_loader.cfg"          # every loader build carries this string (the Windows launcher checks the same)
REG_KEY = "[Software\\\\Wine\\\\AppDefaults\\\\recettear.exe\\\\DllOverrides]"
REG_VAL = '"d3d8"="native,builtin"'
DECK_CFG = """# rml_loader.cfg — Recettear Mod Loader settings, written by steamdeck/install.py (edit freely; it is kept on
# reinstall).  Keys: loader.toml in the mod-loader repo.  The in-game Options -> Display Settings page changes most
# of these live.
display=borderless
# widescreen: the picture fills the screen (16:10 on the Deck), the HUD at the edges
aspect=fill
vsync=on
# the game's speed follows its frame rate: on a display slower than 60 Hz (the Deck's refresh slider, Steam's frame
# limiter) auto keeps the game at full speed and shows fewer frames.  off = the game's own behaviour.
pace=auto
# sleep instead of busy-waiting between frames (less CPU, same speed)
powersave=auto
"""
UA = {"User-Agent": "recettear-mod-loader-deck-installer"}


def die(msg):
    print("error: " + msg, file=sys.stderr)
    sys.exit(1)


def fetch(url):
    with urllib.request.urlopen(urllib.request.Request(url, headers=UA), timeout=60) as r:
        return r.read()


# ── Steam ──
def steam_roots():
    home = os.path.expanduser("~")
    seen, out = set(), []
    for p in (".local/share/Steam", ".steam/steam", ".steam/root",
              ".var/app/com.valvesoftware.Steam/.local/share/Steam"):
        d = os.path.realpath(os.path.join(home, p))
        if os.path.isdir(d) and d not in seen:
            seen.add(d)
            out.append(d)
    return out


def libraries():
    libs = []
    for root in steam_roots():
        libs.append(root)
        vdf = os.path.join(root, "steamapps", "libraryfolders.vdf")
        if os.path.isfile(vdf):
            for m in re.finditer(r'"path"\s+"([^"]+)"', open(vdf, encoding="utf-8", errors="replace").read()):
                libs.append(m.group(1).replace("\\\\", "\\"))
    seen, out = set(), []
    for l in libs:
        r = os.path.realpath(l)
        if r not in seen and os.path.isdir(os.path.join(r, "steamapps")):
            seen.add(r)
            out.append(r)
    return out


def find_game(override=None):
    if override:
        if not os.path.isfile(os.path.join(override, EXE)):
            die(f"{override} has no {EXE}")
        lib = os.path.dirname(os.path.dirname(os.path.dirname(os.path.realpath(override))))
        return os.path.realpath(override), lib
    for lib in libraries():
        acf = os.path.join(lib, "steamapps", f"appmanifest_{APPID}.acf")
        if not os.path.isfile(acf):
            continue
        m = re.search(r'"installdir"\s+"([^"]+)"', open(acf, encoding="utf-8", errors="replace").read())
        game = os.path.join(lib, "steamapps", "common", m.group(1) if m else "Recettear")
        if os.path.isfile(os.path.join(game, EXE)):
            return game, lib
    die("Recettear (Steam app 70400) is not installed in any Steam library found "
        f"({', '.join(libraries()) or 'none'}); install it, or pass --game DIR")


def game_running():
    """a process with an argument ENDING in recettear.exe (Wine's S:\\…\\recettear.exe, Proton's …/recettear.exe)"""
    me = os.getpid()
    for pid in os.listdir("/proc"):
        if not pid.isdigit() or int(pid) == me:
            continue
        try:
            args = open(f"/proc/{pid}/cmdline", "rb").read().split(b"\0")
        except OSError:
            continue
        if any(x.strip().lower().endswith(EXE.encode()) for x in args):
            return True
    return False


# ── the loader dll ──
def has_marker(path):
    try:
        return MARKER in open(path, "rb").read()
    except OSError:
        return False


def loader_dll(arg):
    here = os.path.dirname(os.path.abspath(__file__)) if "__file__" in globals() else os.getcwd()
    for p in ([arg] if arg else []) + [os.path.join(here, "d3d8.dll"), os.path.join(here, "..", "d3d8.dll")]:
        if p and os.path.isfile(p):
            if not has_marker(p):
                die(f"{p} is not a Recettear Mod Loader build")
            return open(p, "rb").read(), p
    print(f"downloading the loader from the latest release of github.com/{REPO} …")
    rel = json.loads(fetch(f"https://api.github.com/repos/{REPO}/releases/latest"))
    zips = [a for a in rel.get("assets", []) if a["name"].endswith(".zip")]
    if not zips:
        die("the latest release has no zip asset")
    z = zipfile.ZipFile(io.BytesIO(fetch(zips[0]["browser_download_url"])))
    names = [n for n in z.namelist() if n.lower().endswith("/d3d8.dll") or n.lower() == "d3d8.dll"]
    if not names:
        die(f"{zips[0]['name']} has no d3d8.dll")
    data = z.read(names[0])
    if MARKER not in data:
        die("the downloaded d3d8.dll is not a loader build")
    return data, f"{zips[0]['name']} ({rel.get('tag_name', '?')})"


# ── Proton prefix: the per-exe DLL override ──
def user_reg(lib):
    return os.path.join(lib, "steamapps", "compatdata", APPID, "pfx", "user.reg")


def reg_has_override(path):
    if not os.path.isfile(path):
        return False
    lines = open(path, encoding="utf-8", errors="replace").read().splitlines()
    for i, l in enumerate(lines):
        if l.startswith(REG_KEY):
            for m in lines[i + 1:]:
                if m.startswith("["):
                    break
                if m.strip().lower().startswith('"d3d8"='):
                    return "native" in m.lower()
    return False


def reg_set_override(path, on):
    text = open(path, encoding="utf-8", errors="replace").read()
    bak = path + ".rml-backup"
    if not os.path.exists(bak):
        shutil.copy2(path, bak)
    lines, out, i = text.splitlines(), [], 0
    found = False
    while i < len(lines):
        l = lines[i]
        if l.startswith(REG_KEY):
            found = True
            block = [l]
            i += 1
            while i < len(lines) and not lines[i].startswith("["):
                if not lines[i].strip().lower().startswith('"d3d8"='):
                    block.append(lines[i])
                i += 1
            if on:
                # keep the header + #time line, then our value, then the rest
                hdr = [x for x in block if x.startswith("[") or x.startswith("#")]
                rest = [x for x in block if not (x.startswith("[") or x.startswith("#"))]
                block = hdr + [REG_VAL] + [x for x in rest if x.strip()] + [""]
            else:
                rest = [x for x in block[1:] if x.strip() and not x.startswith("#")]
                block = block if rest else []   # drop the key when it held only ours
                if block and block[-1].strip():
                    block.append("")
            out.extend(block)
            continue
        out.append(l)
        i += 1
    if on and not found:
        if out and out[-1].strip():
            out.append("")
        out += [REG_KEY + " 0", REG_VAL, ""]
    tmp = path + ".rml-tmp"
    with open(tmp, "w", encoding="utf-8", newline="\n") as f:
        f.write("\n".join(out) + ("\n" if not out or out[-1] != "" else ""))
    os.replace(tmp, path)


# ── mods ──
def ver_key(v):
    return [int(x) if x.isdigit() else x for x in re.split(r"[.\-]", v)]


def install_mods(game, ids, registry_url):
    reg = json.loads(fetch(registry_url))
    mods = {m["id"]: m for m in reg.get("mods", [])}
    if ids == ["*"]:
        ids = list(mods)
    unknown = [i for i in ids if i not in mods]
    if unknown:
        die(f"not in the registry: {', '.join(unknown)} (available: {', '.join(mods)})")
    man_path = os.path.join(game, "rml_installed.json")
    man = json.load(open(man_path)) if os.path.isfile(man_path) else {"mods": {}}
    man.setdefault("mods", {})
    src = reg.get("source", {}).get("name", "recettear-mods")
    for mid in ids:
        v = max(mods[mid]["versions"], key=lambda x: ver_key(x["version"]))
        placed = []
        for f in v["files"]:
            if f.get("kind") != "download":
                print(f"  {mid}: skipping {f.get('dest')} ({f.get('kind')}: use the Windows launcher for this one)")
                continue
            dest = f["dest"].replace("\\", "/")
            if dest.startswith("/") or ".." in dest.split("/"):
                die(f"{mid}: unsafe destination {dest}")
            data = fetch(f["url"])
            if hashlib.sha256(data).hexdigest() != f["sha256"].lower():
                die(f"{mid}: {dest} failed its sha256 check — nothing more installed")
            path = os.path.join(game, *dest.split("/"))
            os.makedirs(os.path.dirname(path), exist_ok=True)
            with open(path + ".rml-tmp", "wb") as o:
                o.write(data)
            os.replace(path + ".rml-tmp", path)
            placed.append(dest)
        old = man["mods"].get(mid, {}).get("files", [])
        for stale in set(old) - set(placed):
            try:
                os.remove(os.path.join(game, *stale.split("/")))
            except OSError:
                pass
        man["mods"][mid] = {"version": v["version"], "source": src, "files": placed}
        print(f"  {mid} {v['version']}: {len(placed)} file(s)")
    with open(man_path + ".rml-tmp", "w") as o:
        json.dump(man, o, indent=2)
    os.replace(man_path + ".rml-tmp", man_path)


# ── commands ──
def cmd_status(a):
    game, lib = find_game(a.game)
    d = os.path.join(game, "d3d8.dll")
    print(f"game:     {game}")
    print(f"loader:   {'installed' if has_marker(d) else 'foreign d3d8.dll' if os.path.exists(d) else 'not installed'}")
    reg = user_reg(lib)
    print(f"override: {'set' if reg_has_override(reg) else 'not set' if os.path.isfile(reg) else 'no Proton prefix yet (run the game once)'}")
    mp = os.path.join(game, "rml_installed.json")
    mods = json.load(open(mp)).get("mods", {}) if os.path.isfile(mp) else {}
    print("mods:     " + (", ".join(f"{k} {v.get('version')}" for k, v in sorted(mods.items())) or "none"))
    print(f"settings: {'rml_loader.cfg' if os.path.isfile(os.path.join(game, 'rml_loader.cfg')) else 'defaults'}")


def cmd_install(a):
    game, lib = find_game(a.game)
    print(f"game: {game}")
    if game_running():
        die("Recettear is running — quit it first")
    reg = user_reg(lib)
    if not a.no_prefix and not os.path.isfile(reg):
        die("the game's Proton prefix doesn't exist yet: start Recettear once from Steam (to the title screen), quit, "
            "then run this again.  (Or skip this step with --no-prefix and set the game's Launch Options to\n"
            '    WINEDLLOVERRIDES="d3d8=n,b" %command%\n  yourself.)')
    data, origin = loader_dll(a.dll)
    d = os.path.join(game, "d3d8.dll")
    if os.path.exists(d) and not has_marker(d):
        die(f"{d} exists and is not the loader (another wrapper?) — move it away first")
    with open(d + ".rml-tmp", "wb") as o:
        o.write(data)
    os.replace(d + ".rml-tmp", d)
    print(f"loader: d3d8.dll from {origin}")
    ids = ["*"] if a.all else [] if a.mods == "" else (a.mods.split(",") if a.mods else DEFAULT_MODS)
    if ids:
        print("mods:")
        install_mods(game, [i.strip() for i in ids if i.strip()], a.registry)
    cfg = os.path.join(game, "rml_loader.cfg")
    if not os.path.exists(cfg):
        open(cfg, "w").write(DECK_CFG)
        print("settings: rml_loader.cfg (Deck defaults)")
    else:
        print("settings: kept your rml_loader.cfg")
    if not a.no_prefix:
        if not reg_has_override(reg):
            reg_set_override(reg, True)
        print(f"proton: d3d8 override set in {reg}")
    print("\nDone.  Start Recettear from Steam as usual (Game Mode is fine).  In the game: Options -> press Up on the "
          "first row -> Left / Right for the mods' pages (Display Settings, …).  Undo: python3 install.py uninstall")


def cmd_uninstall(a):
    game, lib = find_game(a.game)
    if game_running():
        die("Recettear is running — quit it first")
    d = os.path.join(game, "d3d8.dll")
    if has_marker(d):
        os.remove(d)
        print("removed d3d8.dll")
    chain = os.path.join(game, "d3d8_chain.dll")
    if os.path.exists(chain) and not os.path.exists(d):
        os.replace(chain, d)
        print("restored the previous d3d8.dll")
    reg = user_reg(lib)
    if reg_has_override(reg):
        reg_set_override(reg, False)
        print("removed the Proton d3d8 override")
    if a.purge:
        mp = os.path.join(game, "rml_installed.json")
        if os.path.isfile(mp):
            for m in json.load(open(mp)).get("mods", {}).values():
                for f in m.get("files", []):
                    try:
                        os.remove(os.path.join(game, *f.split("/")))
                    except OSError:
                        pass
        for n in ("rml_installed.json", "rml_loader.cfg", "rml_mods.cfg", "rml.log"):
            try:
                os.remove(os.path.join(game, n))
            except OSError:
                pass
        for root, dirs, files in os.walk(os.path.join(game, "mods"), topdown=False):
            if not os.listdir(root):
                os.rmdir(root)
        print("purged mods, settings and the log (saves untouched)")
    print("The game is vanilla again.")


def main():
    p = argparse.ArgumentParser(description="Recettear Mod Loader installer for Steam Deck / Linux (Proton).")
    p.add_argument("command", nargs="?", default="install", choices=["install", "uninstall", "status"])
    p.add_argument("--mods", help=f"comma-separated mod ids (default: {','.join(DEFAULT_MODS)}; '' = loader only)")
    p.add_argument("--all", action="store_true", help="every mod in the registry")
    p.add_argument("--game", help="the folder holding recettear.exe (default: found in your Steam libraries)")
    p.add_argument("--dll", help="a loader d3d8.dll to install (default: beside this script, else the latest release)")
    p.add_argument("--registry", default=REGISTRY, help="mod registry URL")
    p.add_argument("--no-prefix", action="store_true", help="don't touch the Proton prefix (set Launch Options yourself)")
    p.add_argument("--purge", action="store_true", help="uninstall: also remove mods, settings and the log")
    a = p.parse_args()
    {"install": cmd_install, "uninstall": cmd_uninstall, "status": cmd_status}[a.command](a)


if __name__ == "__main__":
    main()
