# HANDOFF — current checkpoint

Orient: this → [SESSIONS.md](SESSIONS.md) (pick the next session) → [DESIGN.md](DESIGN.md) →
[ENGINE-MAP.md](ENGINE-MAP.md). Engine facts live in `../openrecet` (record new ones there).

## Where we are (2026-11-27, S6 done)

- `nix develop --command make -C core` → `build/d3d8.dll` (C + C++: d3d8to9, ImGui; static libstdc++).
- Graphics: `backend=d3d9` (default) = game → d3d8_wrap (+ widescreen remap) → d3d8to9 → `d3d9_shim` → system d3d9;
  `backend=d3d8` = passthrough. Boot settings in `rml_loader.cfg` (`core/gfx.h`); **live** via `mod.gfx.apply`
  (retail's own Reset path; S5). F10 = dev overlay.
- Widescreen (`core/wide.h`): `aspect=fill|16:9|…`, HUD table `profiles/en-1.108/hud.txt`.
- Native UI (`core/lua/ui.lua`, `mod.ui.native`): pages in the title + pause Options; [M] `display` mod uses it.
- Camera (`mod.game.camera`, API 1.5): mod modes in the shop's Button-4 cycle; [M] `free-camera`.
- Mod API 1.5 (MOD-FORMAT.md ✅ rows). Tools: TESTING.md "Commands (S3/S4/S5)".
- Gates after touching graphics / UI: `rml test R tests/lua/{gfx,wide,hooks,ui}.lua` (ui.lua: `--mods ui_demo`, @fresh),
  `rml det market-buy-display --end-at 1640 --cfg-a width=640 height=480 --cfg-b width=854 height=480 aspect=fill`,
  camera: `rml test R tests/lua/camera.lua` (on `up R --movie market-buy-display --end-at 1640 --mods free-camera`),
  `rml det market-buy-display --base cam_det --mods cam_det,free-camera --end-at 1640`,
  `rml det title-options --mods display,ui_demo`, `rml det pause-options-saved --mods display,ui_demo`.
- Both repos local only — **no GitHub repo / push until the PoC mods work with showcase screenshots
  (owner 2026-11-26)**.

## Next: S7 — first person

Per SESSIONS.md S7. Notes from S6:
- Register with `mod.game.camera.add_mode{name="first_person", …}` AFTER free-camera (cycle order = registration order;
  mods load alphabetically? check `rml.log` "mode added" order). `pose(p)`: eye at Recette's head (pos `0x56da1d8..e0`),
  target from look angles; `set_yaw_offset` turns retail's yaw target so WASD stays camera-relative.
- FOV / near: not in the binding yet — the projection call `0x45bc5b` (fov `0x73de3a0`, near 1.0, far 350) is one of
  wide.c's 18 hooked PerspectiveFovRH sites: add the override there (render only).
- Hiding Recette's own billboard + shadow: walker `0x4552d0` / leaf `0x45a56f`, shadows `0x45aa36` / `0x46f648` [?].
- Text a mod draws fills retail's glyph cache: masked in det (`env-draw.txt`), not a sim change.
- Owner checks due: S4 / S5 / S6 sheets (`/mnt/ephemeral/recettear-mod-loader/s{4,5,6}-sheets/`), cutestation feel check
  (display + free camera): shortcut → load a save → shop → Button 4 twice.

## S6 notes (reference)
- Pose edit point, cycle point, yaw step, glyph cache: openrecet `docs/findings/house-camera-and-modes.md`.
- `tests/mods/cam_det` logs `mode / active / stage class / scene mode` transitions — the quickest way to see when the
  free camera hands back.

## S5 notes from the S6 handoff (reference)
- `mod.ui.native.help_box(x, y, lines)`; draw only inside retail's scene (a render call-site post).
- FFI in mods: make ctypes once (`ffi.typeof`).
- S5 deviations to pick up later: pause-menu entries (S8), boot-time Reset flash, revert timer — SESSIONS "S5 result".

## Owner's desktop shortcut (2026-11-26)

"Recettear (modded)" on cutestation's desktop → `C:\rml-play\recettear.exe` (a play copy: game data + the Steamless
exe + its own save.dat, copied once from the Steam dir; the Steam install stays vanilla). `tools/win_install.py`
refreshes it (session end, CLAUDE.md). Its `rml_loader.cfg` starts as borderless / 2× / vsync and is the owner's to
edit afterwards; `VERSION.txt` says which commits are installed.

## Steam exe on cutestation

`tools/win_steam.py TAG --cfg … [--frames F,F] [--alttab S]` (the S1 recipe as one command: stage →
rhost-runner job in the interactive session with `SteamAppId=SteamGameId=70400` → fetch → remove what it added).
RAM on that box: assumed fine unless results look odd (owner 2026-11-26; memslammer 2 h clean, opensummoners'
long tests still failed there).

## S5 notes (reference)
- Options hosts, panel / hand / glyph calls, header art rects: openrecet `docs/findings/options-page-hosts.md`.
- `mod.ui.native.state()` = {page, row, top, header, pages} — what the page is showing (tests).

## S4 notes (reference)
- Every 2D draw is `DrawPrimitiveUP` FVF `0x1c4`; HUD widgets are atlas plates; pause background = scene RT
  (stretched) + a transparent full-screen overlay (`pause_bg_rete.tga`) — openrecet `widescreen-2d-and-projection.md`.
- `rml det` across aspects: the projection x-scale dwords are render state (`tests/lockstep/env-size.txt`).
- Fast wine size for wide work: 854×480 (view 640×480); `tests/mods/wide_inv` + `tools/sheet.py` for sheets.

## S3 notes (reference)
- Retail reaches its back buffer only through GetBackBuffer / GetRenderTarget; any 4:3 `0x5cbc04/08` scales the
  whole frame; device loss path verified (openrecet `winmain-and-bootstrap.md` "Back-buffer size, …").
- The SkinnedMesh objects' `D3DCAPS8` copies differ per D3D implementation → `tests/lockstep/env-d3d.txt`.

## S2 notes (reference)
- `on_tick` = sim_a `0x4536cb` post; `on_render` = render `0x4547ab` pre/post; clock `0x47be2f`
  (tick math in `../openrecet/docs/findings/winmain-and-bootstrap.md` "Dispatch order").
- The game pauses its loop on `WM_ACTIVATE` inactive (`0x73dfca0`): `keepactive=1` (or lockstep) hides it.
