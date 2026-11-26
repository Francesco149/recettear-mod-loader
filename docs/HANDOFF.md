# HANDOFF — current checkpoint

Orient: this → [SESSIONS.md](SESSIONS.md) (pick the next session) → [DESIGN.md](DESIGN.md) →
[ENGINE-MAP.md](ENGINE-MAP.md). Engine facts live in `../openrecet` (record new ones there).

## Where we are (2026-11-26, S1 done)

- `nix develop --command make -C core` → `build/d3d8.dll` (proxy: wraps IDirect3D8 + device, forwards the rest
  to `system32\d3d8.dll` or `rml_loader.cfg chain=`). Bring-up inside the first `Direct3DCreate8`: edition by
  FNV-1a-64 of the live `.text` (`en-1.108`), cfg, LuaJIT, `mods\` scan, frame hook on render `0x4547ab`,
  dev server. Provenance of the forked sotes core: [core/UPSTREAM.md](../core/UPSTREAM.md).
- `tools/rml up R --mods hello [--exe steam] [--save SHA] [--no-proxy]`, `ping/lua/wait/shot/log/down/ls`
  (wine, own prefix + Xvfb per run under `/mnt/ephemeral/recettear-mod-loader/`). `rml shot` = the back
  buffer (look at it).
- Examples: `examples/hello` (Lua), `examples/native_hello` (C, `make -C examples/native_hello`);
  `tests/mods/bad_init`, `bad_frame` (isolation).
- Both repos local only — **no GitHub repo / push until the PoC mods work with showcase screenshots
  (owner 2026-11-26)**.

## Steam exe on cutestation (done 2026-11-26)

Bring-up verified on the real Steam exe (sha256 `079b5b67…`) with a real GPU: `edition en-1.108 (steam)`,
frame hook armed, hello + a back-buffer shot at frame 600 (title, LOAD GAME row from the owner's save).
How (no human needed): drop `d3d8.dll` + `mods\` into `C:\Program Files (x86)\Steam\steamapps\common\Recettear`,
queue a job in the rhost runner (`C:\orc-rhost\queue\<id>.job.ps1`, interactive session) that starts
`recettear.exe` with `SteamAppId=SteamGameId=70400` set (Steam then adopts it). Plain `steam://rungameid/70400`
or a bare exe launch stops at Steam's launch-option chooser (two launch entries) and needs a click. Remove
our files afterwards. RAM on that box still provisional (memslammer).

## Next: S2 — hooks, symbols, input, lockstep

Per SESSIONS.md S2. Notes from S1:
- The forked hook registry (`mod.hook.entry/typed`) is in but only the Tier-1 native path is exercised
  (native_hello on `0x47b73c`); S2 adds the tests (sotes `core/test/` harnesses not forked yet).
- `on_tick` = sim_a `0x4536cb`; `on_render` pre/post = `0x4547ab` entry/exit; the lockstep clock = `0x47be2f`
  (tick math in `../openrecet/docs/findings/winmain-and-bootstrap.md` "Dispatch order").
- The game pauses its loop on `WM_ACTIVATE` inactive (`0x73dfca0`): under Xvfb (no WM) it stays active; a
  keepactive like sotes' may be needed on a real desktop for `rml` on cutestation.
