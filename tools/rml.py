#!/usr/bin/env python3
"""rml — run the REAL retail Recettear with the mod loader in it, under wine, for agents and tests.

  tools/rml up R [--exe unpacked|steam] [--mods hello,...] [--save @fresh|SHA|PATH] [--cfg k=v ...] [--no-proxy]
  tools/rml ping R                       # frame / armed / edition / presents (no Lua)
  tools/rml lua R 'return mod.edition'   # Lua on the engine thread, JSON result; -f FILE for a file
  tools/rml wait R 'expr'                # poll a Lua expression until truthy
  tools/rml shot R [OUT.png] [--x]       # the back buffer of the next Present (--x: the whole X screen)
  tools/rml log R [-n 40]                # tail of rml.log
  tools/rml down R | down --all
  tools/rml ls

Forked from ../sotes-mod-loader/tools/sml.py.  Everything lives under $RML_HOME
(/mnt/ephemeral/recettear-mod-loader): its OWN wine prefix (copies per parallel run), one Xvfb per run,
run dirs of symlinked game assets + a hard-linked exe + copied save/ini.  Processes are stopped by pid
only; `wineserver -k` only on the run's own prefix.

Exes: `unpacked` = the Steamless exe (openrecet staged_retail); `steam` = the SteamStub exe — under wine
there is no Steam client, so SteamStub stops at "Application load error 5:0000065434" after imports
resolve: `up` then only proves the DllMain attach (the full Steam check runs on cutestation with Steam).

Saves: @fresh (no save.dat), a sha256 prefix of a blob in ../openrecet/tests/scenarios/**/_saves/, or a
path (.sav.gz or raw save.dat).
"""
import argparse
import binascii
import glob
import gzip
import json
import os
import shutil
import signal
import socket
import subprocess
import sys
import time

HOME = os.environ.get("RML_HOME", "/mnt/ephemeral/recettear-mod-loader")
PREFIX = os.path.join(HOME, "prefix")
RUNS = os.path.join(HOME, "runs")
ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
OPENRECET = os.path.join(os.path.dirname(ROOT), "openrecet")
MODS_REPO = os.environ.get("RML_MODS", os.path.join(os.path.dirname(ROOT), "recettear-mods"))
STAGED = "/mnt/ephemeral/openrecet/staged_retail"
STEAM_DIR = "/mnt/ephemeral/Steam/steamapps/common/Recettear"
EXES = {"unpacked": os.path.join(STAGED, "recettear.unpacked.exe"), "steam": os.path.join(STEAM_DIR, "recettear.exe")}
ASSETS = ["bgm", "bin", "bmpdata.bin", "ef", "lnkdatas.bin", "xfile", "xfile2", "recet_op.wmv", "manual", "custom.exe"]
LOG = "rml.log"


def die(msg, code=1):
    print(msg, file=sys.stderr)
    sys.exit(code)


def run_dir(r):
    return os.path.join(RUNS, r)


def meta(r):
    p = os.path.join(run_dir(r), "run.json")
    if not os.path.exists(p):
        die(f"no run {r} (rml up {r})")
    return json.load(open(p))


def alive(pid):
    try:
        os.kill(pid, 0)
        return True
    except OSError:
        return False


def slot_prefix(slot):
    return PREFIX if slot == 0 else f"{PREFIX}-{slot}"


def ensure_prefix():
    if not os.path.exists(os.path.join(PREFIX, "system.reg")):
        os.makedirs(PREFIX, exist_ok=True)
        subprocess.run(["wineboot", "-i"], env=dict(os.environ, WINEPREFIX=PREFIX, WINEDEBUG="-all"),
                       stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        subprocess.run(["wineserver", "-w"], env=dict(os.environ, WINEPREFIX=PREFIX))


def free_slot():
    """one run per wine prefix (one wineserver each; never touch another run's).  Slot 0 = the base prefix."""
    used = set()
    for r in os.listdir(RUNS) if os.path.isdir(RUNS) else []:
        p = os.path.join(RUNS, r, "run.json")
        if os.path.exists(p):
            m = json.load(open(p))
            if alive(m["game_pid"]):
                used.add(m.get("slot", 0))
    slot = next(i for i in range(64) if i not in used)
    if slot and not os.path.exists(os.path.join(slot_prefix(slot), "system.reg")):
        ensure_prefix()
        subprocess.run(["cp", "-a", PREFIX, slot_prefix(slot)], check=True)
    return slot


NULL_SINK = "rml_silent"


def silent_sink():
    """a PipeWire/Pulse null sink: DirectSound keeps a real device, nothing reaches the speakers."""
    try:
        sinks = subprocess.run(["pactl", "list", "short", "sinks"], capture_output=True, text=True, timeout=5).stdout
        if NULL_SINK not in sinks:
            subprocess.run(["pactl", "load-module", "module-null-sink", f"sink_name={NULL_SINK}",
                            f"sink_properties=device.description={NULL_SINK}"], capture_output=True, timeout=5)
        return NULL_SINK
    except (OSError, subprocess.SubprocessError):
        return None


def wine_env(display, port, slot, proxy):
    e = dict(os.environ)
    ov = "mscoree,mshtml="
    if proxy:
        ov = "d3d8=n,b;" + ov
    e.update(WINEPREFIX=slot_prefix(slot), WINEDEBUG="-all", WINEDLLOVERRIDES=ov, DISPLAY=display,
             RML_DEVSERVER=str(port))
    sink = silent_sink()
    if sink:
        e["PULSE_SINK"] = sink
    else:
        e["WINEDLLOVERRIDES"] += ";winepulse.drv,winealsa.drv=d"
    return e


def free_display():
    for n in range(400, 500):
        if not os.path.exists(f"/tmp/.X11-unix/X{n}") and not os.path.exists(f"/tmp/.X{n}-lock"):
            return n
    die("no free X display")


def free_port():
    s = socket.socket()
    s.bind(("127.0.0.1", 0))
    p = s.getsockname()[1]
    s.close()
    return p


def find_save(spec):
    if os.path.exists(spec):
        return spec
    hits = sorted(set(glob.glob(os.path.join(OPENRECET, "tests", "scenarios", "**", "_saves", spec + "*.sav.gz"),
                                recursive=True)))
    shas = {os.path.basename(h) for h in hits}
    if len(shas) != 1:
        die(f"save {spec}: {len(shas)} matches under ../openrecet/tests/scenarios/**/_saves")
    return hits[0]


# ── the dev-server client ─────────────────────────────────────────────────────
def request(m, line, timeout=30):
    s = socket.create_connection(("127.0.0.1", m["port"]), timeout=timeout)
    s.sendall(line.encode() + b"\n")
    buf = b""
    while not buf.endswith(b"\n"):
        k = s.recv(65536)
        if not k:
            break
        buf += k
    s.close()
    txt = buf.decode(errors="replace").rstrip("\n")
    st, _, payload = txt.partition(" ")
    out, i = [], 0
    while i < len(payload):
        c = payload[i]
        if c == "\\" and i + 1 < len(payload):
            out.append({"n": "\n", "r": "\r", "\\": "\\"}.get(payload[i + 1], payload[i + 1]))
            i += 2
        else:
            out.append(c)
            i += 1
    return st == "ok", "".join(out)


def lua(m, code, timeout=30):
    return request(m, "lua " + binascii.hexlify(code.encode()).decode(), timeout)


def read_log(d):
    p = os.path.join(d, LOG)
    return open(p, errors="replace").read() if os.path.exists(p) else ""


# ── commands ──────────────────────────────────────────────────────────────────
def cmd_up(a):
    exe_src = EXES.get(a.exe) or die(f"--exe: {' | '.join(EXES)}")
    d = run_dir(a.run)
    if os.path.exists(os.path.join(d, "run.json")) and alive(meta(a.run)["game_pid"]):
        die(f"run {a.run} is up (rml down {a.run})")
    shutil.rmtree(d, ignore_errors=True)
    os.makedirs(d)
    for f in ASSETS:
        src = os.path.join(STAGED, f)
        if os.path.exists(src):
            os.symlink(os.path.realpath(src), os.path.join(d, f))
    shutil.copy(os.path.join(STAGED, "recet.ini"), d)
    try:
        os.link(exe_src, os.path.join(d, "recettear.exe"))      # hard link: the app dir stays the run dir
    except OSError:
        shutil.copy(exe_src, os.path.join(d, "recettear.exe"))
    if not a.no_proxy:
        dll = os.path.join(ROOT, "build", "d3d8.dll")
        if not os.path.exists(dll):
            die("no build/d3d8.dll — nix develop --command make -C core")
        shutil.copy(dll, d)
        os.makedirs(os.path.join(d, "mods"))
        for mname in filter(None, (a.mods or "").split(",")):
            for base in (os.path.join(MODS_REPO, "mods"), os.path.join(ROOT, "examples"), os.path.join(ROOT, "tests", "mods")):
                src = os.path.join(base, mname)
                if os.path.isdir(src):
                    if not os.path.exists(os.path.join(src, "init.lua")) and os.path.exists(os.path.join(src, mname + ".dll")):
                        shutil.copy(os.path.join(src, mname + ".dll"), os.path.join(d, "mods"))   # native mod
                    else:
                        shutil.copytree(src, os.path.join(d, "mods", mname))
                    break
            else:
                die(f"mod {mname}: not in {MODS_REPO}/mods, examples/ or tests/mods/")
        cfg = {}
        for kv in a.cfg or []:
            k, _, v = kv.partition("=")
            cfg[k] = v
        with open(os.path.join(d, "rml_loader.cfg"), "w") as f:
            for k, v in cfg.items():
                f.write(f"{k}={v}\n")
    if a.save != "@fresh":
        src = find_save(a.save)
        raw = gzip.open(src).read() if src.endswith(".gz") else open(src, "rb").read()
        open(os.path.join(d, "save.dat"), "wb").write(raw)

    import fcntl
    ensure_prefix()
    lk = open(os.path.join(HOME, "display.lock"), "w")
    fcntl.flock(lk, fcntl.LOCK_EX)        # parallel `up`s claim display + port + prefix slot one at a time
    disp, port, slot = free_display(), free_port(), free_slot()
    log = open(os.path.join(d, "x.log"), "w")
    xv = subprocess.Popen(["Xvfb", f":{disp}", "-screen", "0", "1280x1024x24", "-nolisten", "tcp"],
                          stdout=log, stderr=log, start_new_session=True)
    for _ in range(100):
        if os.path.exists(f"/tmp/.X11-unix/X{disp}"):
            break
        time.sleep(0.05)
    wl = open(os.path.join(d, "wine.log"), "w")
    g = subprocess.Popen(["wine", "recettear.exe"], cwd=d, env=wine_env(f":{disp}", port, slot, not a.no_proxy),
                         stdout=wl, stderr=wl, start_new_session=True)
    m = {"run": a.run, "exe": a.exe, "proxy": not a.no_proxy, "display": f":{disp}", "port": port, "xvfb_pid": xv.pid,
         "game_pid": g.pid, "slot": slot, "dir": d, "started": time.time()}
    json.dump(m, open(os.path.join(d, "run.json"), "w"), indent=1)
    fcntl.flock(lk, fcntl.LOCK_UN)
    t0 = time.time()
    while time.time() - t0 < a.timeout:
        if not alive(g.pid):
            die(f"game exited during boot — rml log {a.run}", 2)
        log_txt = read_log(d)
        if a.no_proxy:
            if time.time() - t0 > a.settle:
                print(f"{a.run}: up (no proxy) display {m['display']} dir {d}")
                return
        elif a.exe == "steam":
            if "attach host=" in log_txt and time.time() - t0 > 8:
                up = "bring-up" in log_txt
                print(f"{a.run}: steam exe — attach logged; bring-up {'REACHED' if up else 'not reached (no Steam client)'}"
                      f" display {m['display']} dir {d}")
                return
        else:
            try:
                ok, txt = request(m, "ping", timeout=2)
                if ok and "armed=1" in txt:
                    print(f"{a.run}: up ({txt}) display {m['display']} port {port} dir {d}")
                    return
            except OSError:
                pass
        time.sleep(0.5)
    die(f"{a.run}: not up after {a.timeout}s — rml log {a.run}", 3)


def cmd_ping(a):
    ok, txt = request(meta(a.run), "ping", timeout=5)
    print(txt)
    sys.exit(0 if ok else 1)


def cmd_lua(a):
    code = open(a.file).read() if a.file else " ".join(a.code)
    ok, txt = lua(meta(a.run), code, timeout=a.timeout)
    print(txt)
    sys.exit(0 if ok else 1)


def cmd_wait(a):
    """poll a Lua expression until truthy (prints its last value); exit 4 on timeout"""
    m = meta(a.run)
    t0, txt = time.time(), ""
    while time.time() - t0 < a.timeout:
        ok, txt = lua(m, a.expr)
        if not ok:
            die(txt)
        if txt not in ("null", "false", "0", '""'):
            print(txt)
            return
        time.sleep(a.every)
    print(f"timeout; last = {txt}")
    sys.exit(4)


def winpath(p):
    return "Z:" + os.path.realpath(p).replace("/", "\\")


def cmd_shot(a):
    """the back buffer of the next Present (the game's own frame); --x = the whole X screen"""
    m = meta(a.run)
    out = a.out or os.path.join(m["dir"], f"shot-{int(time.time() * 1000)}.png")
    if not a.x and m.get("proxy"):
        bmp = os.path.join(m["dir"], "_shot.bmp")
        if os.path.exists(bmp):
            os.unlink(bmp)
        ok, txt = lua(m, f"return mod.screen.shot([[{winpath(bmp)}]])")
        if ok and txt == "true":
            # the "[shot] … -> path" log line is written after fclose: wait for it so the BMP is complete
            want, t0 = f"-> {winpath(bmp)}", time.time()
            while want not in read_log(m["dir"]) and time.time() - t0 < 10:
                time.sleep(0.1)
            subprocess.run(["magick", bmp, out], check=True)
            os.unlink(bmp)
            print(out)
            return
        print(f"back-buffer shot failed ({txt}); falling back to the X screen", file=sys.stderr)
    xwd = subprocess.run(["xwd", "-root", "-display", m["display"], "-silent"], capture_output=True, check=True).stdout
    subprocess.run(["magick", "xwd:-", out], input=xwd, check=True)
    print(out)


def cmd_log(a):
    lines = read_log(meta(a.run)["dir"]).splitlines()
    print("\n".join(lines[-a.n:]))


def stop(m):
    for k in ("game_pid", "xvfb_pid"):
        pid = m.get(k)
        if pid and alive(pid):
            try:
                os.killpg(pid, signal.SIGTERM)
            except OSError:
                pass
    for _ in range(50):
        if not any(m.get(k) and alive(m[k]) for k in ("game_pid", "xvfb_pid")):
            return
        time.sleep(0.2)
    for k in ("game_pid", "xvfb_pid"):
        pid = m.get(k)
        if pid and alive(pid):
            try:
                os.killpg(pid, signal.SIGKILL)
            except OSError:
                pass


def cmd_down(a):
    runs = sorted(os.listdir(RUNS)) if a.all else [a.run]
    for r in runs:
        p = os.path.join(RUNS, r, "run.json")
        if os.path.exists(p):
            m = json.load(open(p))
            was_up = alive(m["game_pid"])
            stop(m)
            if was_up:   # that run's own prefix only
                subprocess.run(["wineserver", "-k"], env=dict(os.environ, WINEPREFIX=slot_prefix(m.get("slot", 0))),
                               stderr=subprocess.DEVNULL)
            print(f"{r}: down")


def cmd_ls(a):
    for r in sorted(os.listdir(RUNS)) if os.path.isdir(RUNS) else []:
        p = os.path.join(RUNS, r, "run.json")
        if os.path.exists(p):
            m = json.load(open(p))
            print(f"{r:16} {m['exe']:8} {'proxy' if m.get('proxy') else 'vanilla':7} "
                  f"{'UP' if alive(m['game_pid']) else 'down':5} {m['display']} port {m['port']}")


def main():
    ap = argparse.ArgumentParser(prog="rml", description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sp = ap.add_subparsers(dest="cmd", required=True)
    p = sp.add_parser("up"); p.add_argument("run"); p.add_argument("--exe", default="unpacked")
    p.add_argument("--mods"); p.add_argument("--save", default="@fresh"); p.add_argument("--cfg", nargs="*")
    p.add_argument("--no-proxy", action="store_true", help="vanilla: no d3d8.dll (baseline)")
    p.add_argument("--settle", type=float, default=20, help="--no-proxy: seconds to wait before returning")
    p.add_argument("--timeout", type=float, default=90); p.set_defaults(f=cmd_up)
    p = sp.add_parser("ping"); p.add_argument("run"); p.set_defaults(f=cmd_ping)
    p = sp.add_parser("lua"); p.add_argument("run"); p.add_argument("code", nargs="*"); p.add_argument("-f", "--file")
    p.add_argument("--timeout", type=float, default=30); p.set_defaults(f=cmd_lua)
    p = sp.add_parser("wait"); p.add_argument("run"); p.add_argument("expr"); p.add_argument("--timeout", type=float, default=60)
    p.add_argument("--every", type=float, default=0.25); p.set_defaults(f=cmd_wait)
    p = sp.add_parser("shot"); p.add_argument("run"); p.add_argument("out", nargs="?")
    p.add_argument("--x", action="store_true", help="the X screen instead of the back buffer"); p.set_defaults(f=cmd_shot)
    p = sp.add_parser("log"); p.add_argument("run"); p.add_argument("-n", type=int, default=40); p.set_defaults(f=cmd_log)
    p = sp.add_parser("down"); p.add_argument("run", nargs="?"); p.add_argument("--all", action="store_true"); p.set_defaults(f=cmd_down)
    p = sp.add_parser("ls"); p.set_defaults(f=cmd_ls)
    a = ap.parse_args()
    a.f(a)


if __name__ == "__main__":
    main()
