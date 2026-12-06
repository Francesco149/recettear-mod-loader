#!/usr/bin/env python3
"""release.py — build the player's downloads: build/dist/recettear-mod-loader-<version>.zip (Windows) and
build/dist/RecettearModLauncher (Linux / Steam Deck: one file, the loader DLL embedded; upload it as its own release
asset so https://github.com/Francesco149/recettear-mod-loader/releases/latest/download/RecettearModLauncher works)

  tools/release.py [--no-build]

Contents: recettear-launcher.exe (launcher/, 64-bit), d3d8.dll (core/, the loader), install-steamdeck.py
(steamdeck/install.py: Steam Deck / Linux), README.txt, LICENSES/.  No game
files, no mods (the launcher installs those from the registry).  Version = RML_ML_VERSION (core/loader_internal.h).
Builds both parts first (nix devshells) unless --no-build.
"""
import argparse, glob, hashlib, os, re, shutil, subprocess, sys, zipfile

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
EXE = os.path.join(ROOT, "launcher", "target", "x86_64-pc-windows-gnu", "release", "recettear-launcher.exe")
LINUX = os.path.join(ROOT, "launcher", "target", "x86_64-unknown-linux-gnu", "release", "recettear-launcher")

README = """Recettear Mod Loader {ver}
===========================

For Recettear: An Item Shop's Tale (Steam, English 1.108).  You need your own copy of the game.

Install
  1. Unzip this folder anywhere (not inside the game folder).
  2. Run recettear-launcher.exe.  It finds the Steam install; otherwise pick the folder that holds recettear.exe.
  3. Browse -> install the mods you want.
  4. Launch -> "Launch game".  The launcher puts the loader (d3d8.dll) beside the game exe; nothing else in
     the game folder is changed, and recettear.exe itself is never modified.

Steam Deck / Linux (Steam + Proton)
  Download RecettearModLauncher (a separate file on the release page), double-click it in Desktop Mode, press
  "Install Recettear Mods", return to Gaming Mode: "Recettear Mods" in your library switches mods, plays stock, and
  holds the settings.  Hold L1 while the game starts for a one-time run without mods.
  Tested on Proton Experimental 11.0 (build experimental-11.0-20261203b).  If a future Proton breaks the mods: play
  stock, and pick Proton 11.0-3 in Recettear -> Properties -> Compatibility (tested too).
  Recettear's "Launch Configuration Tool" opens the same mod screen (the game's own tool stays one button away).
  No launcher: install-steamdeck.py (Konsole: python3 install-steamdeck.py; --mods a,b | --all; uninstall; status).

In game
  - Options (title or pause) has the mods' pages: Up from the first row, then Left / Right.
  - F10 = the developer overlay.

Uninstall
  Launch tab -> "Uninstall proxy" (removes d3d8.dll).  Delete the mods\\ folder, rml_loader.cfg, rml_mods.cfg and
  rml.log from the game folder if you want no trace.  Your saves are ordinary Recettear saves either way.

Trouble
  The game folder's rml.log says what the loader did.  rml_loader.cfg: enabled=0 turns the loader off;
  backend=d3d8 is the plain graphics path.

Licences of the bundled parts: LICENSES\\.
"""


def sh(*cmd):
    print("+", " ".join(cmd)); subprocess.run(cmd, cwd=ROOT, check=True)


def nix_path(shell_var):
    return subprocess.run(["nix", "develop", "--command", "sh", "-c", f"echo ${shell_var}"], cwd=ROOT,
                          capture_output=True, text=True, check=True).stdout.strip().splitlines()[-1]


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--no-build", action="store_true")
    a = ap.parse_args()
    ver = re.search(r'RML_ML_VERSION "([^"]+)"', open(os.path.join(ROOT, "core", "loader_internal.h")).read()).group(1)
    if not a.no_build:
        sh("nix", "develop", "--command", "make", "-C", "core", "-j16")
        sh("nix", "develop", ".#launcher", "--command", "cargo", "build", "--manifest-path", "launcher/Cargo.toml",
           "-p", "rml-gui", "--release", "--target", "x86_64-pc-windows-gnu")
        os.environ["RML_EMBED_DLL"] = os.path.join(ROOT, "build", "d3d8.dll")
        os.environ["RML_EMBED_WINEXE"] = EXE   # the Windows launcher, installed as the game's custom.exe
        sh("nix", "develop", ".#launcher", "--command", "cargo", "zigbuild", "--manifest-path", "launcher/Cargo.toml",
           "-p", "rml-gui", "--release", "--target", "x86_64-unknown-linux-gnu.2.28")
    name = f"recettear-mod-loader-{ver}"
    out = os.path.join(ROOT, "build", "dist", name)
    shutil.rmtree(out, ignore_errors=True); os.makedirs(os.path.join(out, "LICENSES"))
    shutil.copy(EXE, out)
    shutil.copy(os.path.join(ROOT, "build", "d3d8.dll"), out)
    shutil.copy(os.path.join(ROOT, "steamdeck", "install.py"), os.path.join(out, "install-steamdeck.py"))
    open(os.path.join(out, "README.txt"), "w", newline="\r\n").write(README.format(ver=ver))
    lic = {"recettear-mod-loader.txt": os.path.join(ROOT, "LICENSE"),
           "MinHook.txt": os.path.join(ROOT, "core", "minhook", "LICENSE.txt"),
           "d3d8to9.md": os.path.join(ROOT, "core", "d3d8to9", "LICENSE.md"),
           "DearImGui.txt": os.path.join(nix_path("IMGUI_DIR"), "LICENSE.txt"),
           "LuaJIT.txt": os.path.join(nix_path("LUAJIT_SRC"), "COPYRIGHT"),
           "ComicRelief-OFL.txt": os.path.join(ROOT, "core", "fonts", "ComicRelief-OFL.txt")}
    for dst, src in lic.items():
        shutil.copy(src, os.path.join(out, "LICENSES", dst)); os.chmod(os.path.join(out, "LICENSES", dst), 0o644)
    shutil.copy(os.path.join(ROOT, "launcher", "gui", "assets", "DejaVu-LICENSE.txt"), os.path.join(out, "LICENSES", "DejaVuSans.txt"))
    z = out + ".zip"
    with zipfile.ZipFile(z, "w", zipfile.ZIP_DEFLATED, compresslevel=9) as zf:
        for d, _, fs in os.walk(out):
            for f in sorted(fs):
                p = os.path.join(d, f); zf.write(p, os.path.join(name, os.path.relpath(p, out)))
    print(f"{z}: {os.path.getsize(z) / 1e6:.1f} MB  sha256 {hashlib.sha256(open(z, 'rb').read()).hexdigest()}")
    lin = os.path.join(ROOT, "build", "dist", "RecettearModLauncher")
    shutil.copy(LINUX, lin); os.chmod(lin, 0o755)
    if open(os.path.join(ROOT, "build", "d3d8.dll"), "rb").read() not in open(lin, "rb").read():
        sys.exit("RecettearModLauncher doesn't embed this build's d3d8.dll (RML_EMBED_DLL)")
    print(f"{lin}: {os.path.getsize(lin) / 1e6:.1f} MB  sha256 {hashlib.sha256(open(lin, 'rb').read()).hexdigest()}")


if __name__ == "__main__":
    main()
