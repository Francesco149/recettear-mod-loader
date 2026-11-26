# Testing (plan — S0)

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
