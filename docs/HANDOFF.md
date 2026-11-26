# HANDOFF — current checkpoint

Orient: this → [SESSIONS.md](SESSIONS.md) (pick the next session) → [DESIGN.md](DESIGN.md) →
[ENGINE-MAP.md](ENGINE-MAP.md). Engine facts live in `../openrecet` (record new ones there).

## Where we are (2026-11-26, S3 done)

- `nix develop --command make -C core` → `build/d3d8.dll` (C + C++: d3d8to9, ImGui; static libstdc++).
- Graphics: `backend=d3d9` (default) = game → d3d8_wrap → d3d8to9 → `d3d9_shim` → system d3d9; `backend=d3d8` =
  passthrough. Settings in `rml_loader.cfg`, documented in `core/gfx.h`: `display width height scale vsync refresh
  depth menubar overlay chain chain9`. F10 = dev overlay.
- Mod API 1.2 (MOD-FORMAT.md ✅ rows). `tools/rml` + `tools/win_steam.py` (cutestation one-shots) — TESTING.md
  "Commands (S3)".
- Gates to rerun after touching graphics: `rml test R tests/lua/gfx.lua` (any cfg), `rml det market-buy-display
  --end-at 1640 --cfg-a backend=d3d8 --cfg-b backend=d3d9 [width=… scale=…]`.
- Both repos local only — **no GitHub repo / push until the PoC mods work with showcase screenshots
  (owner 2026-11-26)**.

## Next: S4 — widescreen + HUD

Per SESSIONS.md S4. Notes from S3:
- The shim already letterboxes: S4 makes the picture the full output — `gfx.c geometry()` stops forcing 4:3 when
  `aspect=` asks for it; the game buffer becomes out × scale (retail's 2D then needs the remap: it scales x **and** y
  by `w/640`).
- `rml det` masks `tests/lockstep/env-size.txt` when the sides' cfg differ; S4's 2D remap writes the same quad
  array (`0x605208..`), so the mask stays valid — keep checking that nothing else differs.
- Screens at 2× under wine are slow (llvmpipe); use `day2-shop` / `dungeon0-wipe` + `tests/mods/shot_frames`.
- Owner feel check due on cutestation: borderless / exclusive 1080p 2×, alt-tab, F10 overlay (one command:
  `tools/win_steam.py feel --cfg display=borderless scale=2 --secs 600` runs it for 10 min on the desktop).
- Open owner decision still: unlock-menu option (b).

## Owner's desktop shortcut (2026-11-26)

"Recettear (modded)" on cutestation's desktop → `C:\rml-play\recettear.exe` (a play copy: game data + the Steamless
exe + its own save.dat, copied once from the Steam dir; the Steam install stays vanilla). `tools/win_install.py`
refreshes it (session end, CLAUDE.md). Its `rml_loader.cfg` starts as borderless / 2× / vsync and is the owner's to
edit afterwards; `VERSION.txt` says which commits are installed.

## Steam exe on cutestation

`tools/win_steam.py TAG --cfg … [--frames F,F] [--alttab S]` (the S1 recipe as one command: stage →
rhost-runner job in the interactive session with `SteamAppId=SteamGameId=70400` → fetch → remove what it added).
RAM on that box still provisional (memslammer).

## S3 notes (reference)
- Retail reaches its back buffer only through GetBackBuffer / GetRenderTarget; any 4:3 `0x5cbc04/08` scales the
  whole frame; device loss path verified (openrecet `winmain-and-bootstrap.md` "Back-buffer size, …").
- The SkinnedMesh objects' `D3DCAPS8` copies differ per D3D implementation → `tests/lockstep/env-d3d.txt`.

## S2 notes (reference)
- `on_tick` = sim_a `0x4536cb` post; `on_render` = render `0x4547ab` pre/post; clock `0x47be2f`
  (tick math in `../openrecet/docs/findings/winmain-and-bootstrap.md` "Dispatch order").
- The game pauses its loop on `WM_ACTIVATE` inactive (`0x73dfca0`): `keepactive=1` (or lockstep) hides it.
