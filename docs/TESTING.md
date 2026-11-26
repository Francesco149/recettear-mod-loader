# Testing

| layer | what | where |
|---|---|---|
| host tests | core units (hooks, executor, snapshot, cfg, symgen) under `nix develop` | maximus |
| `tools/rml` | the REAL exe + our `d3d8.dll` under wine, own prefix per run under `/mnt/ephemeral/recettear-mod-loader/runs/`, Xvfb; `up R [--exe steam\|unpacked] [--mods a,b] [--save SHA\|@fresh] [--cfg k=v]`, `lua R 'expr'` (engine thread, JSON), `play R "<rd movie>"`, `shot R out.png` (our back buffer — LOOK at it), `test R tests/x.lua`, `log`, `down` | maximus (default), cutestation |
| lockstep | loader clock hook: the tick sees exactly 1/60 s per loop and waits for worker loads, so N loops = N ticks; `rml movie` records/replays per-tick pad masks | both |
| `rml det MOVIE --mods X` | replay with and without mod X; compare per-tick state hash (sim globals, party, actors, RNG) + final `save.dat` → **render-only proof** | maximus |
| save round trip | save with all mods on → load in the vanilla exe (no proxy) → same state | maximus |
| visual | screenshots per scene × setting; human eyes for layout (S4/S5), recolour (S8), HD (S9) | both |
| feel | cutestation, owner: frame pacing, 165 Hz, mouse look, fullscreen/alt-tab | cutestation |

Saves: openrecet's probe saves (`tests/scenarios/*/_saves`, `tools/drive/SAVES.md`) + `@fresh`; never committed.
Never ask the owner to reconstruct state: one command (`rml up … --save SHA`) + what to look for.

## Commands (S2)

- `tools/rml test R tests/lua/hooks.lua` — hook registry / executor / input / symbols on the real exe (11 checks).
- `tools/rml tap R "D . A .*60 ~"` — rd-style input injected through the pad filter (one token per tick).
- `tools/rml up R --movie SCEN|PATH [--end-at F --dump-at F,..]` — lockstep replay of an openrecet flat trace
  (its `savefile` is staged); `--record` records the real input (lockstep, realtime) to `<run>/record.jsonl`.
- `tools/rml det [MOVIE] --mods X [--base Y] --end-at F [--also-dump F,..]` — the render-only gate: the same
  movie with and without X, sparse dumps diffed outside `tests/lockstep/volatile.txt`; heap/COM pointer
  diffs (both values in non-exe mappings) are listed apart and don't fail it. `--calibrate` (no `--mods`) runs
  the base twice and adds every diff to the volatile set. Both sides run in ONE run dir (`det`): the game keeps
  its path in memory.
- Lockstep fidelity: `market-buy-display` under the loader matches rhost's RNG trajectory (openrecet
  `docs/findings/in-process-retail-host.md` §13).

## Commands (S3)

- `tools/rml up R --cfg width=1920 height=1080 scale=2 [display=windowed|borderless|exclusive] [backend=d3d8]` — graphics
  settings (core/gfx.h); Xvfb is 2560×1600 by default (`--screen WxH`).
- `tools/rml shot R OUT.png [--game]` — the output (what the user sees) or the render-scale game buffer.
- `tools/rml test R tests/lua/gfx.lua` — geometry vs retail's globals, both shot sizes, a device loss through retail's
  own Reset path (14 checks).
- `tools/rml det MOVIE --cfg-a backend=d3d8 --cfg-b backend=d3d9 [--cfg …both]` — per-side cfg: the backend gate.
- `tests/mods/shot_frames` + `frames.txt` (gitignored, one lockstep frame per line) — the same pictures under any
  backend / scale from one movie (`--movie S --pace turbo --mods shot_frames`).
- `tools/win_steam.py TAG --cfg … [--frames F,F] [--alttab S]` — the Steam exe on cutestation (real GPU) for a few
  seconds via the rhost runner; fetches rml.log + shots, removes everything it added to the game dir.
- Under wine the renderer is llvmpipe: a 2880×2160 game buffer replays at ~10 fps (pick short movies:
  `day2-shop` 4.4k frames, `dungeon0-wipe` 6k).

