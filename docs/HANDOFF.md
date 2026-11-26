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

## Human queue

1. **Steam exe bring-up** (wine has no Steam client; SteamStub stops before `Direct3DCreate8`). On cutestation
   with Steam running: copy `build/d3d8.dll` + `examples/hello` (as `mods\hello\`) into the Steam Recettear
   folder, launch from Steam, then check `rml.log` there for `bring-up … edition en-1.108 (steam)` and
   `[mod] hello: hello from …`. Remove `d3d8.dll` afterwards. Provisional until memslammer is clean.

## Next: S2 — hooks, symbols, input, lockstep

Per SESSIONS.md S2. Notes from S1:
- The forked hook registry (`mod.hook.entry/typed`) is in but only the Tier-1 native path is exercised
  (native_hello on `0x47b73c`); S2 adds the tests (sotes `core/test/` harnesses not forked yet).
- `on_tick` = sim_a `0x4536cb`; `on_render` pre/post = `0x4547ab` entry/exit; the lockstep clock = `0x47be2f`
  (tick math in `../openrecet/docs/findings/winmain-and-bootstrap.md` "Dispatch order").
- The game pauses its loop on `WM_ACTIVATE` inactive (`0x73dfca0`): under Xvfb (no WM) it stays active; a
  keepactive like sotes' may be needed on a real desktop for `rml` on cutestation.
