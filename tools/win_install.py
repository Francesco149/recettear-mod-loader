#!/usr/bin/env python3
"""win_install.py — keep the owner's "Recettear (modded)" desktop shortcut on cutestation on the latest build.

  tools/win_install.py [--no-build] [--force-cfg]

C:\\rml-play is a separate play copy (the Steam install stays vanilla): game data copied once from the Steam dir,
the owner's Steamless exe (recettear.unpacked.exe) as recettear.exe (no Steam needed), save.dat copied once
(after that the play copy keeps its own saves). Every run: build, then replace d3d8.dll + mods\\ (every mod in
../recettear-mods/mods) and write VERSION.txt; rml_loader.cfg is written only if missing (the owner may edit it;
--force-cfg resets it). Refuses while the play copy is running (the dll is locked). Creates / refreshes the
desktop shortcut. Host: $RHOST_WIN (default win-wifi).
"""
import argparse, os, subprocess, sys, time

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
MODS = os.path.join(ROOT, "..", "recettear-mods", "mods")
EXAMPLES = ["dashboard"]   # + these from examples/
HOST = os.environ.get("RHOST_WIN", "win-wifi")
STEAM = r"C:\Program Files (x86)\Steam\steamapps\common\Recettear"
PLAY = r"C:\rml-play"
CFG = """# rml_loader.cfg — Recettear Mod Loader settings (keys: core/gfx.h in the mod-loader repo).
# Edit freely: tools/win_install.py never overwrites this file (unless --force-cfg).
display=borderless
scale=2
vsync=on
# widescreen: the picture fills the monitor (Hor+), HUD at the screen edges (hud=0..100 % of the way)
aspect=fill
# width=1920
# height=1080
# backend=d3d8
"""


def ssh(cmd, check=True):
    # Stop on the first error, exit 0 otherwise (PowerShell's exit code is just the last command's $?)
    r = subprocess.run(["ssh", HOST, "$ErrorActionPreference = 'Stop'\n" + cmd + "\nexit 0"], capture_output=True, text=True)
    if check and r.returncode:
        err = "\n".join(l for l in r.stderr.splitlines() if not l.startswith("**"))
        sys.exit(f"ssh {HOST} failed ({r.returncode}) on:\n{cmd[:300]}\n--\n{r.stdout[-600:]}{err[-1200:]}")
    return r.stdout.strip()


def git(*a, cwd=ROOT):
    return subprocess.run(["git", *a], cwd=cwd, capture_output=True, text=True).stdout.strip()


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--no-build", action="store_true"); ap.add_argument("--force-cfg", action="store_true")
    a = ap.parse_args()
    if not a.no_build:
        r = subprocess.run(["nix", "develop", "--command", "make", "-C", "core", "-j16"], cwd=ROOT, capture_output=True, text=True)
        if r.returncode:
            sys.exit("build failed:\n" + r.stdout[-1500:] + r.stderr[-1500:])
    dll = os.path.join(ROOT, "build", "d3d8.dll")

    running = ssh(f"Get-Process recettear -ErrorAction SilentlyContinue | Where-Object {{ $_.Path -like '{PLAY}\\*' }} | "
                  "Select-Object -ExpandProperty Id", check=False)
    if running:
        sys.exit(f"the play copy is running (pid {running}) — close the game and rerun")

    # one-time: the play copy of the game
    ssh(f"""$s = '{STEAM}'; $p = '{PLAY}'
New-Item -ItemType Directory -Force $p | Out-Null
foreach ($d in 'bgm','bin','ef','xfile','xfile2','manual') {{ if (-not (Test-Path "$p\\$d") -and (Test-Path "$s\\$d")) {{ Copy-Item -Recurse "$s\\$d" $p }} }}
foreach ($f in 'bmpdata.bin','lnkdatas.bin','recet.ini','recet_op.wmv','save.dat') {{ if (-not (Test-Path "$p\\$f") -and (Test-Path "$s\\$f")) {{ Copy-Item "$s\\$f" $p }} }}
if (-not (Test-Path "$p\\recettear.exe")) {{ Copy-Item "$s\\recettear.unpacked.exe" "$p\\recettear.exe" }}""")

    # the build + mods
    stage = "/mnt/ephemeral/recettear-mod-loader/win/install"
    subprocess.run(["rm", "-rf", stage]); os.makedirs(os.path.join(stage, "mods"))
    subprocess.run(["cp", dll, stage], check=True)
    names = sorted(n for n in os.listdir(MODS) if os.path.isfile(os.path.join(MODS, n, "mod.toml"))) if os.path.isdir(MODS) else []
    for n in names:
        subprocess.run(["cp", "-r", os.path.join(MODS, n), os.path.join(stage, "mods", n)], check=True)
    for n in EXAMPLES:   # loader examples the owner uses too (dev overlay only: F10)
        subprocess.run(["cp", "-r", os.path.join(ROOT, "examples", n), os.path.join(stage, "mods", n)], check=True)
    names = names + EXAMPLES
    open(os.path.join(stage, "rml_loader.cfg"), "w", newline="\r\n").write(CFG)
    # the launcher beside the game (it then uses that d3d8.dll as its bundled loader) + its installed-mods list, so
    # these hand-copied mods show up in it with their settings
    import json, tomllib
    man = {"mods": {}}
    for n in names:
        md = os.path.join(stage, "mods", n)
        t = tomllib.load(open(os.path.join(md, "mod.toml"), "rb"))["mod"]
        files = sorted(os.path.relpath(os.path.join(d, f), stage).replace(os.sep, "/") for d, _, fs in os.walk(md) for f in fs)
        man["mods"][t["id"]] = {"version": t["version"], "source": "examples" if n in EXAMPLES else "recettear-mods", "files": files}
    json.dump(man, open(os.path.join(stage, "rml_installed.json"), "w"), indent=2)
    launcher = os.path.join(ROOT, "launcher", "target", "x86_64-pc-windows-gnu", "release", "recettear-launcher.exe")
    if os.path.isfile(launcher):
        subprocess.run(["cp", launcher, stage], check=True)
    ver = (f"loader {git('log', '-1', '--format=%h %cs %s')}{' (+uncommitted)' if git('status', '--porcelain', '--', 'core') else ''}\n"
           f"mods   {git('log', '-1', '--format=%h %cs %s', cwd=os.path.join(ROOT, '..', 'recettear-mods'))}\n"
           f"mods:  {', '.join(names) or '-'}\ninstalled {time.strftime('%Y-%m-%d %H:%M')}\n")
    open(os.path.join(stage, "VERSION.txt"), "w", newline="\r\n").write(ver)
    up = PLAY.replace("\\", "/") + "/_new"
    ssh(f"Remove-Item -Recurse -Force '{PLAY}\\_new' -ErrorAction SilentlyContinue")
    subprocess.run(["scp", "-q", "-r", stage, f"{HOST}:{up}"], check=True)
    force = "$true" if a.force_cfg else "$false"
    ssh(f"""$p = '{PLAY}'; $n = "$p\\_new"
Copy-Item -Force "$n\\d3d8.dll" $p; Copy-Item -Force "$n\\VERSION.txt" $p; Copy-Item -Force "$n\\rml_installed.json" $p
if (Test-Path "$n\\recettear-launcher.exe") {{
  if (Get-Process recettear-launcher -ErrorAction SilentlyContinue | Where-Object {{ $_.Path -like "$p\\*" }}) {{ 'LAUNCHER OPEN - its exe was not replaced (close it and rerun)' }}
  else {{ Copy-Item -Force "$n\\recettear-launcher.exe" $p }}
}}
if ({force} -or -not (Test-Path "$p\\rml_loader.cfg")) {{ Copy-Item -Force "$n\\rml_loader.cfg" $p }}
Remove-Item -Recurse -Force "$p\\mods" -ErrorAction SilentlyContinue; Copy-Item -Recurse "$n\\mods" $p
Remove-Item -Recurse -Force $n
$w = New-Object -ComObject WScript.Shell
$l = $w.CreateShortcut([Environment]::GetFolderPath('Desktop') + '\\Recettear (modded).lnk')
$l.TargetPath = "$p\\recettear.exe"; $l.WorkingDirectory = $p; $l.IconLocation = "$p\\recettear.exe,0"
$l.Description = 'Recettear + Recettear Mod Loader (latest build; see VERSION.txt, rml.log)'; $l.Save()""")
    print(ver.rstrip())
    print(f"installed to {HOST}:{PLAY} — desktop shortcut 'Recettear (modded)'")


if __name__ == "__main__":
    main()
