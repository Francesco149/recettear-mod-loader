#!/usr/bin/env python3
"""win_steam.py — run the Steam exe on cutestation with our d3d8.dll for a few seconds, fetch rml.log + shots.

  tools/win_steam.py TAG [--cfg k=v ...] [--mods shot_at,...] [--modcfg mod.k=v ...] [--frames F,F] [--secs 25] [--alttab S] [--dll PATH] [--out DIR]

--frames: shot_frames' list (implies --mods shot_frames).  --alttab S: S seconds in, minimize the game window, wait
3 s, restore + foreground it (exclusive mode: a real device loss → retail's Reset path).

The HANDOFF "Steam exe on cutestation" recipe as one command: stage build/d3d8.dll + mods + rml_loader.cfg into
C:\\orc-rhost\\rml-stage\\TAG, queue a job for the rhost runner (interactive session: a real D3D device) that
copies them into the Steam game dir, starts recettear.exe with SteamAppId/SteamGameId=70400 (Steam adopts it, no
launch-option chooser), waits, stops it, copies rml.log + every mods\\**\\*.bmp back to the stage dir and removes
everything it added to the game dir (files that were already there are never touched).  Host: $RHOST_WIN
(default win-wifi).  Default --out: /mnt/ephemeral/recettear-mod-loader/win/TAG.
"""
import argparse, os, subprocess, sys, time

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
HOST = os.environ.get("RHOST_WIN", "win-wifi")
GAME = r"C:\Program Files (x86)\Steam\steamapps\common\Recettear"
STAGE = r"C:\orc-rhost\rml-stage"
QUEUE = r"C:\orc-rhost\queue"
MOD_DIRS = [os.path.join(ROOT, "..", "recettear-mods", "mods"), os.path.join(ROOT, "examples"), os.path.join(ROOT, "tests", "mods"),
            os.path.join(ROOT, "..", "recettear-mods", "tools", "showcase")]


ALT = """Add-Type -Namespace W -Name U -MemberDefinition '[DllImport("user32.dll")] public static extern bool ShowWindow(System.IntPtr h, int c); [DllImport("user32.dll")] public static extern bool SetForegroundWindow(System.IntPtr h);'
Start-Sleep -Seconds {a.alttab}
$h = (Get-Process -Id $p.Id).MainWindowHandle; 'alttab: minimize ' + $h
[W.U]::ShowWindow($h, 6) | Out-Null; Start-Sleep -Seconds 3
[W.U]::ShowWindow($h, 9) | Out-Null; [W.U]::SetForegroundWindow($h) | Out-Null; 'alttab: restored'
"""


def ssh(cmd, check=True):
    r = subprocess.run(["ssh", HOST, cmd], capture_output=True, text=True)
    if check and r.returncode:
        sys.exit(f"ssh {HOST}: {cmd[:80]}… failed: {r.stderr.strip()[-400:]}")
    return r.stdout


def scp_to(src, dst):
    subprocess.run(["scp", "-q", "-r", src, f"{HOST}:{dst.replace(chr(92), '/')}"], check=True)


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("tag"); ap.add_argument("--cfg", nargs="*", default=[]); ap.add_argument("--mods", default="shot_at")
    ap.add_argument("--secs", type=int, default=25); ap.add_argument("--out")
    ap.add_argument("--frames"); ap.add_argument("--alttab", type=int)
    ap.add_argument("--modcfg", nargs="*", default=[], help="mod.key=value lines for rml_mods.cfg")
    ap.add_argument("--encode", type=int, help="fps: every mods\\**\\NAME_00001.bmp sequence -> out\\NAME.mkv (x264 RGB, near lossless) on the Windows box, BMPs deleted")
    ap.add_argument("--crf", type=int, default=8)
    ap.add_argument("--grab", type=int, metavar="SECS", help="record the desktop for SECS from the game's start (ffmpeg ddagrab, 60 fps, NVENC) -> out\\grab.mkv; use --alttab to put the game in front of other windows: real-time footage (what --encode's frame dump cannot show: the overlay's own fps)")
    ap.add_argument("--dll", default=os.path.join(ROOT, "build", "d3d8.dll"), help="another build's d3d8.dll (A/B runs)")
    a = ap.parse_args()
    if a.frames and "shot_frames" not in a.mods.split(","):
        a.mods = (a.mods + ",shot_frames").strip(",")
    out = a.out or f"/mnt/ephemeral/recettear-mod-loader/win/{a.tag}"
    os.makedirs(out, exist_ok=True)
    loc = os.path.join(out, "stage")
    subprocess.run(["rm", "-rf", loc]); os.makedirs(os.path.join(loc, "mods"))
    subprocess.run(["cp", a.dll, os.path.join(loc, "d3d8.dll")], check=True)
    for m in filter(None, a.mods.split(",")):
        src = next((os.path.join(b, m) for b in MOD_DIRS if os.path.isdir(os.path.join(b, m))), None) or sys.exit(f"mod {m}?")
        subprocess.run(["cp", "-r", src, os.path.join(loc, "mods", m)], check=True)
    if a.frames:
        open(os.path.join(loc, "mods", "shot_frames", "frames.txt"), "w").write("\n".join(a.frames.split(",")) + "\n")
    with open(os.path.join(loc, "rml_loader.cfg"), "w") as f:
        f.write("".join(kv + "\n" for kv in a.cfg))
    with open(os.path.join(loc, "rml_mods.cfg"), "w") as f:
        f.write("".join(kv.replace("=", " = ", 1) + "\n" for kv in a.modcfg))
    st = f"{STAGE}\\{a.tag}"
    ssh(f"Remove-Item -Recurse -Force '{st}' -ErrorAction SilentlyContinue; New-Item -ItemType Directory -Force '{st}' | Out-Null")
    for n in ("d3d8.dll", "rml_loader.cfg", "rml_mods.cfg", "mods"):
        scp_to(os.path.join(loc, n), st + "\\" + n)
    alttab = ALT.format(a=a) if a.alttab else ""
    encode = ""
    if a.encode:
        encode = f"""Get-ChildItem (Join-Path $g 'mods') -Recurse -Filter *_00001.bmp | ForEach-Object {{
  $pre = $_.FullName.Substring(0, $_.FullName.Length - 10)
  $fs = Get-ChildItem ($pre + '_*.bmp') | Sort-Object Name
  $last = [int]$fs[-1].BaseName.Substring($fs[-1].BaseName.Length - 5)
  for ($i = 2; $i -le $last; $i++) {{   # a tick without a Present (a device Reset): the picture stays
    $f = '{{0}}_{{1:D5}}.bmp' -f $pre, $i
    if (-not (Test-Path $f)) {{ Copy-Item ('{{0}}_{{1:D5}}.bmp' -f $pre, ($i - 1)) $f; 'filled ' + (Split-Path $f -Leaf) }}
  }}
  $n = $last
  & $ff -v error -y -framerate {a.encode} -i ($pre + '_%05d.bmp') -c:v libx264rgb -preset veryfast -crf {a.crf} (Join-Path $s ('out\\' + (Split-Path $pre -Leaf) + '.mkv'))
  'encoded ' + (Split-Path $pre -Leaf) + ': ' + $n + ' frames'
  Remove-Item ($pre + '_*.bmp')
}}
"""
    grab0 = grab1 = ""
    if a.grab:
        grab0 = """$grab = Start-Process -FilePath $ff -ArgumentList @('-v','error','-y','-f','lavfi','-i','ddagrab=output_idx=0:framerate=60:draw_mouse=0','-t','%d','-c:v','h264_nvenc','-preset','p5','-rc','constqp','-qp','12',('"' + (Join-Path $s 'out\\grab.mkv') + '"')) -PassThru -WindowStyle Hidden
""" % a.grab
        grab1 = """Wait-Process -Id $grab.Id -Timeout %d -ErrorAction SilentlyContinue   # it ends on its own -t (a killed mkv loses its tail)
if (-not $grab.HasExited) { Stop-Process -Id $grab.Id -Force }
""" % (a.grab + 15)
    rest = a.secs - (a.alttab + 3 if a.alttab else 0)
    job = f"""$ErrorActionPreference = 'Continue'
$g = '{GAME}'; $s = '{st}'
$added = @()
foreach ($n in 'd3d8.dll','rml_loader.cfg','rml.log','rml_mods.cfg','mods') {{ if (-not (Test-Path (Join-Path $g $n))) {{ $added += $n }} }}
if ($added -notcontains 'd3d8.dll' -or $added -notcontains 'mods') {{ 'game dir already has d3d8.dll or mods\\ - refusing'; exit 3 }}
Copy-Item (Join-Path $s 'd3d8.dll') $g; Copy-Item (Join-Path $s 'rml_loader.cfg') $g; Copy-Item -Recurse (Join-Path $s 'mods') $g
if ($added -contains 'rml_mods.cfg') {{ Copy-Item (Join-Path $s 'rml_mods.cfg') $g }}
$ff = (Get-Command ffmpeg -ErrorAction SilentlyContinue).Source; if (-not $ff) {{ $ff = Join-Path $env:LOCALAPPDATA 'Microsoft\\WinGet\\Links\\ffmpeg.exe' }}
New-Item -ItemType Directory -Force (Join-Path $s 'out') | Out-Null
$env:SteamAppId = '70400'; $env:SteamGameId = '70400'
{grab0}$p = Start-Process -FilePath (Join-Path $g 'recettear.exe') -WorkingDirectory $g -PassThru
{alttab}$t0 = Get-Date   # until --secs, the game exits, or a mod writes done.txt
while (((Get-Date) - $t0).TotalSeconds -lt {rest} -and -not $p.HasExited -and -not (Get-ChildItem (Join-Path $g 'mods') -Recurse -Filter done.txt)) {{ Start-Sleep -Milliseconds 500 }}
{grab1}if (-not $p.HasExited) {{ Stop-Process -Id $p.Id -Force }}
Start-Sleep -Seconds 2
New-Item -ItemType Directory -Force (Join-Path $s 'out') | Out-Null
Copy-Item (Join-Path $g 'rml.log') (Join-Path $s 'out') -ErrorAction SilentlyContinue
{encode}Get-ChildItem (Join-Path $g 'mods') -Recurse -Filter *.bmp | ForEach-Object {{ Copy-Item $_.FullName (Join-Path $s 'out') }}
foreach ($n in $added) {{ Remove-Item -Recurse -Force (Join-Path $g $n) -ErrorAction SilentlyContinue }}
'cleaned: ' + ($added -join ',')
"""
    jid = f"rml-{a.tag}-{int(time.time())}"
    jl = os.path.join(out, "job.ps1")
    open(jl, "w").write(job)
    scp_to(jl, f"{QUEUE}\\{jid}.job.ps1.tmp")
    ssh(f"Move-Item '{QUEUE}\\{jid}.job.ps1.tmp' '{QUEUE}\\{jid}.job.ps1'")
    t0 = time.time()
    while time.time() - t0 < a.secs + (600 if a.encode else 120):
        time.sleep(3)
        if ssh(f"Test-Path '{QUEUE}\\{jid}.done'").strip() == "True":
            break
    else:
        sys.exit(f"job {jid} not done in time")
    print(ssh(f"Get-Content '{QUEUE}\\{jid}.out'", check=False).strip())
    subprocess.run(["scp", "-q", "-r", f"{HOST}:{st.replace(chr(92), '/')}/out", out])
    for f in sorted(os.listdir(os.path.join(out, "out"))):
        print(os.path.join(out, "out", f))


if __name__ == "__main__":
    main()
