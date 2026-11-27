# HANDOFF — current checkpoint

Orient: this → [SESSIONS.md](SESSIONS.md) (pick the next session) → [DESIGN.md](DESIGN.md) →
[ENGINE-MAP.md](ENGINE-MAP.md). Engine facts live in `../openrecet` (record new ones there).

## Where we are (2026-11-27, S8 done)

- `nix develop --command make -C core` → `build/d3d8.dll` (C + C++: d3d8to9, ImGui; static libstdc++).
- Graphics: `backend=d3d9` (default) = game → d3d8_wrap (+ widescreen remap) → d3d8to9 → `d3d9_shim` → system d3d9;
  `backend=d3d8` = passthrough. Boot settings in `rml_loader.cfg` (`core/gfx.h`); **live** via `mod.gfx.apply`
  (retail's own Reset path; S5). F10 = dev overlay.
- Widescreen (`core/wide.h`): `aspect=fill|16:9|…`, HUD table `profiles/en-1.108/hud.txt`.
- Native UI (`core/lua/ui.lua`, `mod.ui.native`): pages in the title + pause Options; [M] `display` mod uses it.
- Camera (`mod.game.camera`, API 1.6): mod modes in the shop's Button-4 cycle (`order`), projection override, yaw snap;
  `mod.game.party` (pos / facing / `hide_self`); [M] `free-camera`, [M] `first-person` (+ its Options page).
- Asset layer (S8, `core/assets.h`): texture → path, load-time recolour sets (`core/recolor.h`, C on the loading thread),
  reload-by-glob through retail's own free + loader; [M] `wardrobe` (Options page "Wardrobe", rules in `regions.txt`).
- Mod API 1.8 (MOD-FORMAT.md ✅ rows). Tools: TESTING.md "Commands (S3–S8)"; `rml up --cut F`, `--keep-modcfg`.
- Gates after touching graphics / UI: `rml test R tests/lua/{gfx,wide,hooks,ui}.lua` (ui.lua: `--mods ui_demo`, @fresh),
  `rml det market-buy-display --end-at 1640 --cfg-a width=640 height=480 --cfg-b width=854 height=480 aspect=fill`,
  camera: `rml test R tests/lua/camera.lua` (on `up R --movie market-buy-display --end-at 1640 --mods free-camera`),
  `rml det market-buy-display --base cam_det --mods cam_det,free-camera --end-at 1640`,
  `rml det title-options --mods display,ui_demo`, `rml det pause-options-saved --mods display,ui_demo`,
  first person: `rml test R tests/lua/first_person.lua` (on `up R --movie tear-menu-pages --cut 195 --mods
  free-camera,first-person`) + `tests/lua/fp_display.lua` (on `--movie market-buy-display --cut 1640`),
  wardrobe / assets: `rml test R tests/lua/wardrobe.lua` (on `up R --save @fresh --mods wardrobe`).
- Both repos local only — **no GitHub repo / push until the PoC mods work with showcase screenshots
  (owner 2026-11-26)**.

## Next: S10 — high refresh

Per SESSIONS.md S10 (S9 is built last, after S12 — owner 2026-11-26). Notes:
- Owner checks due: S4–S8 sheets (`/mnt/ephemeral/recettear-mod-loader/s{4,5,6,7,8}-sheets/`), cutestation feel check
  (display, free camera, first person, wardrobe): shortcut → load a save → shop → Button 4 (2 → Free → First Person);
  pause → Options → Up → Right to "Wardrobe".
- Pause-menu entries are still unbuilt (the wardrobe used an Options page) — pick up if a later mod needs one.

## S8 notes (reference)
- Rules authoring: `make -C tools/librecolor`, then `../recettear-mods/tools/wardrobe/wardrobe.py --src
  /mnt/ephemeral/openrecet/extracted_full overlay -o DIR --only GLOB --scale 2` (region map) / `sheet` / `lab IMG X Y`;
  `wardrobe.residue()` (k-means of what no region took) finds missing seeds.
- Slot table / free / reload facts: openrecet `docs/findings/texture-loader.md` (end), ENGINE-MAP "Texture slots".

## S7 notes (reference)
- Party / facing / sites / cc08 + cc04 meanings / door: openrecet `docs/findings/house-camera-and-modes.md` "Party,
  interaction, first person".
- First person changes the sim (yaw + idle facing): `rml det` doesn't apply; its gate is the two test files.
- Tear wins A over the counter when she hovers closer (the counter check moves her aside).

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
