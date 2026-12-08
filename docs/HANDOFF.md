# HANDOFF — current checkpoint

Orient: this → [SESSIONS.md](SESSIONS.md) (pick the next session) → [DESIGN.md](DESIGN.md) →
[ENGINE-MAP.md](ENGINE-MAP.md). Engine facts live in `../openrecet` (record new ones there).

## Where we are (2026-12-08, S25.1 done: boot screens, wide backgrounds' own switch; loader 0.7.1, API 1.26)

- S9 round 1 (SESSIONS "S9 result", API 1.21): `mod.screen.widen` (outpainted side strips), `mod.assets.hd` (N×
  pictures, logical size kept), `mod.proc`; `tools/hd` rml-hd (the user's own files → Real-ESRGAN via ncnn, GPU else
  CPU); [M] **wide-backgrounds** 0.1.0 (strips: `../recettear-mods/tools/widebg`, gitignored), **hd-textures** 0.1.0
  (bin: `tools/hd/stage.sh`, gitignored). Review page: `/mnt/ephemeral/rml-hd/report/s9.html`. Outpaint rounds live in
  `/mnt/ephemeral/rml-hd/wb1` (ComfyUI on ampere: H3-Image restored from cold, 2026-12-07).

- S20 (SESSIONS "S20 result"): setup system, `mod.game.sprites / adventurers / dungeons`, `mod.assets.replace /
  extract / list`, `mod.image.text`, `mod.media.to_wav`, `audio.load_track / set_track`; [M] **summoners** 0.1.0 (needs
  the user's Fortune Summoners).  Engine facts: openrecet `docs/findings/probes/mod-loader-s20-custom-content.md`.
  The loader's version number was not bumped (0.5.x + the parallel S9 work's API 1.21): bump before a release.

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
- High refresh (S10, `core/interp.h`): `fps = 60|auto|N`; above 60 the shim replays each recorded D3D9 frame with matched
  draws interpolated (one tick behind the sim); [M] display's Frame Rate row (default Auto).
- World bindings (S11, `core/lua/world.lua`): items, inventory, shop, customers / haggle, dialog, audio, guild,
  encyclopedia, news, calendar, dungeon, actors; `mod.ui` ImGui panels / windows in the dev overlay; `examples/dashboard`.
  Tests: TESTING "Commands (S11)".
- Rebalance round 1 (S13, API 1.12): `mod.config` presets + generated pages (`core/lua/config.lua`), `mod.store`
  (`core/lua/store.lua`: per-save files `rml_saves\slot_NN.txt` following retail's save / load / backup calls),
  pause-menu pages (`ui.page("pause", …)`), `ui.on_draw`, customers `roster / reputation / budget`; [M] `rebalance`
  0.1.0 (settings page, customer ledger, buy / sell banner). Tests: TESTING "Commands (S13)".
- Rebalance round 2 (S14, API 1.13): `mod.game.customers.on_deal / combo`, `mod.game.orders`, `mod.game.time`
  (`core/lua/world.lua`), `mod.ui.native.toast`, `on_draw(fn, "map")`; [M] `rebalance` 0.2.0 (+ deal history, deal
  result line, trip time on the map, order reminders). Tests: TESTING "Commands (S14)".
- Save protection (S15, API 1.14): `mod.game.save` run identity (`run / slot_run / same_run`), `on_picker`,
  `on_overwrite`, `free / last_slot / cursor`; [M] `rebalance` Save Protection row. Tests: TESTING "Commands (S15)".
- Classic+ rest (S16, API 1.15): `customers.limit()`, `items.stats / stats_text / on_window`, `news.text`,
  `on_draw(fn, "guild")`; [M] `rebalance` 0.3.0 (unreleased): over-budget hint, news on the map + Market menu, stats in
  the item box. Tests: TESTING "Commands (S16)".
- Rebalanced rows (S17, API 1.16): `assets.load / free`, `customers.portrait / on_combo_break`, `orders.late_pickups`,
  `mod.game.text`, `mod.game.events`, `dungeon.drops / bosses / boss_floor`, `camera.project`, `party.set_alpha`,
  `on_draw(fn, "dungeon")`; [M] `rebalance` 0.3.0 (unreleased) + Notebook faces, 1.4, 2.1, 2.2, 3.3, 4.1, 4.2, 4.3.
  Tests: TESTING "Commands (S17)".
- Rebalanced shop rows + first options (S18, API 1.17): `customers.gear / on_want / on_equip`, `debt.scale` (native),
  `time.short_trips`, `inventory.discard_at_home`, `shop.fix_window_table`, `save.write / tag`, `mem.thunk`; [M]
  `rebalance` 2.3, 2.7, 2.8, 3.1, 4.8, 4.11. Tests: TESTING "Commands (S18)".
- Mod API 1.17 (MOD-FORMAT.md ✅ rows); camera modes may add `late(p)` = their view per display refresh (S10.1). Tools: TESTING.md "Commands (S3–S8)"; `rml up --cut F`, `--keep-modcfg`.
- Gates after touching graphics / UI: `rml test R tests/lua/{gfx,wide,hooks,ui}.lua` (ui.lua: `--mods ui_demo`, @fresh),
  `rml det market-buy-display --end-at 1640 --cfg-a width=640 height=480 --cfg-b width=854 height=480 aspect=fill`,
  camera: `rml test R tests/lua/camera.lua` (on `up R --movie market-buy-display --end-at 1640 --mods free-camera`),
  `rml det market-buy-display --base cam_det --mods cam_det,free-camera --end-at 1640`,
  `rml det title-options --mods display,ui_demo`, `rml det pause-options-saved --mods display,ui_demo`,
  first person: `rml test R tests/lua/first_person.lua` (on `up R --movie tear-menu-pages --cut 195 --mods
  free-camera,first-person`) + `tests/lua/fp_display.lua` (on `--movie market-buy-display --cut 1640`),
  wardrobe / assets: `rml test R tests/lua/wardrobe.lua` (on `up R --save @fresh --mods wardrobe`),
  high refresh: `rml test R tests/lua/interp.lua` + `tests/lua/interp_late.lua` (free play, TESTING "Commands (S10)") +
  `rml det market-buy-display --end-at 1640 --cfg-b fps=165 interp_census=1`.
- Both repos public on GitHub since 2026-11-27 (owner): `Francesco149/recettear-mod-loader`, `Francesco149/recettear-mods`
  (MIT; per-mod tags `<id>-<version>` back the registry URLs). Push only when asked.

## S25.1 (2026-12-08): wide backgrounds in every Backgrounds mode, the seam line (loader 0.7.1, API 1.26)

- SESSIONS "S25.1".  [L] `mod.screen.widen_on`, strips in every `fullbg` mode, table rules over a widened picture,
  half-texel seam overlap.  [M] display 0.3.1 (Wide Backgrounds row).  Released: loader `v0.7.1`, `display-0.3.1`.
- Owner check: the title at 1080p on cutestation (no line at the right seam), the new row in Display Settings.

## S25 (2026-12-08): loading screen, setup screens, title line (loader 0.7.0, API 1.25)

- SESSIONS "S25 result".  [L] `core/bootui.c`: loading screen in the game's window from bring-up to the first frame,
  first-time setup as full screens (mouse / touch, keyboard, pad) instead of message boxes, the loader's line on the
  title, `[boot] +N ms` timing lines.  cfg: `bootscreen`, `watermark`.
- Owner checks (Deck): a start with the loading screen (no white 4:3 window); delete `mod_data\summoners\setup.state`
  for the consent screen by pad + touch; after a slow start, the `[boot]` lines of `rml.log` say where the time went.
- **Released 2026-12-08 (owner): loader `v0.7.0`** (GitHub release: zip + `RecettearModLauncher`), and in the registry
  **summoners 0.4.1** + **wide-backgrounds 0.2.0** (first releases, min_loader 0.7.0; tags pushed; the strips are the
  release `wide-backgrounds-strips-7`, a download from it tested under wine: 41 files, 20 pictures widened).  Both
  repos pushed.  [M] `registry.py` now lists git-tracked files only.  The camp's own strips (`mods/summoners/strips`,
  painted sides of Fortune Summoners' picture) are NOT shipped: registry installs get the mirrored sides.
- summoners 0.4.1: the camp's cards keep Recette's standee pixels in place (1:1), so the wardrobe's position rules
  recolour her whole head; the stage lifts the cards (`CARD.lift`) instead.
- Installed: cutestation `C:\rml-play` (win_install) and the Deck (loader by `RecettearModLauncher --setup`, summoners
  0.4.1 copied).  The summoners consent screen is still armed on cutestation (`setup.state` removed); the Deck's was
  run by the owner.
- [M] 3rd showcase (`tools/showcase/showcase3.py`, README "3rd showcase"): the summoners segments + every backdrop
  beat re-captured with wide-backgrounds.

## S24 (2026-12-08): summoners polish (API 1.24, summoners 0.4.0)

- SESSIONS "S24 result".  [L] reloads wait for retail's load thread (the Exit-Game-in-the-Catacombs crash), sprites
  `extra` rows, adventurers `anims` / `on_skill`, `list_menu`, town `wide` / `layout`; [M] real attack clips for the
  three guests, the ice raised early, the camp with framed cards + a guild-style menu + map hint + mirrored wide strips.
- Owner checks: Exit Game inside the Catacombs (Deck: the crash was there); the feel of the new clips; the camp at the
  owner's aspect (cards spread outward in widescreen; 21:9 not looked at).
- Open: painted camp strips (ComfyUI on lame / ampere was not up; `tools/widebg` needs a `--scenes FILE` option for a
  picture outside Recettear's data).

## S22 + S23 (2026-12-07): guest movesets, the Summoners' Camp (API 1.23)

- SESSIONS "S22 + S23 result". [L] `adventurers` moveset / moves / hits, `mod.game.town` (node 7 → scene 16),
  `dialog.source` (fopen redirect), `inventory.give`, on_draw "place"; [M] summoners 0.3.0 (Arche combo + charged thrust,
  Sana water / wind, Stella on Caillou's moveset, the Summoners' Camp: 7 story scenes, 10 chats, daily gift; the
  Catacombs hint over Jade Way).  Loader version not bumped (still 0.6.0 + API 1.23; summoners 0.3.0 notes say min_loader 0.7.0: bump before its release).
- Next: owner feel check (combo / charge timing, scene pacing); more camp activities (a shop variant, b2) if wanted.

## S21 (2026-12-07): the owner's summoners notes, strips from a release, Deck save (API 1.22)

- SESSIONS "S21 result". [L] `mod.net` (setup downloads), `img:scale` linear, `adventurers.add` voices; [M] summoners
  0.2.0 (flip, SE full-figure standees / framed busts, HUD faces from busts, SotES combat voices; setup v3),
  wide-backgrounds 0.2.0 (strips from the release `wide-backgrounds-strips-7`, not yet published: owner's call,
  `tools/widebg/release_strips.py --publish`). Deck: unlocked game in File 20 (backup `save.dat.bak-2026-12-07`).
- Next: S22 guest movesets, S23 a SotES place in town (both RE'd: openrecet probes/mod-loader-s21-*).

## S9.1 (2026-12-07): aluet seam, HD strips, pixel sprites, default set, loader 0.6.0

- aluet: its picture has a bright 1-px border column → `widen` `inset` (strips cover k columns) + canvases from the
  edge-fixed picture, regenerated (Qwen-Edit s2); strips now exported at native scale (`../recettear-mods/tools/widebg`
  README "v6").  HD: `rml-hd --widen` upscales [L | picture | R] together → `<pack>widebg\<strip>.png`, the loader
  prefers them (re-picked on assets.hd / reload).  rml-hd retries NaN / black-block tiles (Intel UHD 630 Vulkan).
- hd-textures `pixel_sprites` = off (default) | sharp | mmpx (bmp/chr never through the AI model).
- Default set (Linux setup, install.py, Browse → "Install recommended mods") + wide-backgrounds, hd-textures, summoners.
- Fresh installs tested: Windows (`tools/win_launcher.py fresh_wide2 … --cfg display=borderless aspect=fill
  setup_trust=summoners`: 9 mods, summoners setup, HD pack on the RTX 5060, title strips HD); Deck `--setup` from a
  local registry (9 mods installed, handheld cfg; old install in `~/rml-backup-2026-12-07` on the Deck); wine
  (consent dialog answered Yes by xdotool, setup 308 files).  Not yet: the game on the Deck (owner was playing).
- Owner 2026-12-07 (later): **no upscaling ships at all** — hd-textures parked (`unlisted`, out of the default set): the
  upscales look painted on the UI too.  The product = stock assets + widescreen + the wide backgrounds.
- aluet v7: feathered seam (inset 8, PNG alpha ramp, the strip's own edge step removed; widebg `feather`): the right
  seam's line and molding step gone in game (wine 2520×1080); page `/mnt/ephemeral/rml-hd/report/widebg_v7.html`.
- Earlier the same day: backgrounds are NOT AI-upscaled (detail loss): hd-textures excludes bg_* / worldmap_* / title_bg2 /
  boukenguild_bg and no longer passes --widen (strips + pictures = the game's own magnification); the wide strips stay.
  A fresh Windows install = borderless + fill.  Setup dialogs take the pad (A = Yes, B = No; Deck-tested).
- Deck (2026-12-07): fresh `--setup` → Game Mode: consent by pad, summoners setup, HD pack on the GPU under Proton
  (491 pictures, 202 s), widened title at 16:10.  Pages: `/mnt/ephemeral/rml-hd/report/widebg_v6.html` (strips),
  `hd_showcase.html` (stock vs HD as shipped; shots `/mnt/ephemeral/rml-hd/showcase2`).
- Unreleased: wide-backgrounds / hd-textures / summoners need the strips + hd bin served (gitignored) and loader 0.6.0.

## Next: S9 follow-ups (owner decisions first), then the S12 leftovers

- S9 open: how the strips ship (commit vs release asset) and where rml-hd's 20 MB bin lives (mod vs loader zip);
  owner eyes on the picks (review page) and on hd-textures in play; HD glyphs for 1440p+ (hook 0x47cf22's upload);
  bmp/chr sprite sheets (pixel art; off by default); mesh textures (xfile/) not in the pack.

- **Rebalance + QoL** ([M] `docs/mods/rebalance.md`, progress table in [M] `mods/rebalance/README.md`; owner rule: what
  it needs lands as reusable core API, the mod holds policy + numbers). Rounds 1 and 2 + 4.12 + S16 done (SESSIONS "S13
  result" .. "S16 result"). Next, in the draft's build order:
  1. Classic+ and Rebalanced's built rows are all in (S17, S18); rebalance 0.3.0 waits for the owner's play check and
     release call (owner checks: S18 "Open" + the S18 rows).
  2. 4.4 boss retry done (S19, loader 0.5.0 / API 1.19, rebalance 0.4.0). Next in the draft: 2.4 / 2.5 / 2.9 / 3.4 / 3.5 / 4.7 (opinion-split rows) last.
  3. Lua hooks never run off the engine thread (the day summary, loading): a hook there needs native code
     (`mem.thunk`, as `debt.scale`).
- Stray "8" on the price dial (S13.1): confirmed fixed (owner 2026-11-28; `C:\rml-play\rml.log` shows `[assets]
  address of freed bmp/item_win.tga / data_win.tga … reused` on Windows — the cause was the stale texture → path map).
- Released 2026-11-28 (owner): loader `v0.2.0` (API 1.14; GitHub release with the zip) + `rebalance-0.2.0` in the registry.

- S12 released (2026-11-27): GitHub release `v0.1.0` (`build/dist/*.zip` + the showcase video's README copy); README opens
  with the overlay + wardrobe picture and the step-by-step install. Showcase video: [M] `tools/showcase/RECIPE.md` (the recipe for the next one) + `showcase.py`
  (clips = `tools/win_steam.py … --mods …,video --encode 60`; the overlay clip = `--grab N --alttab 5`, real time).
  Launcher: works (owner 2026-11-28). Leftovers: the owner uploads `~/Videos/showcase/showcase_1080p60.mp4` to YouTube and
  drags `showcase_readme.mp4` (now 9.1 MB; the release asset is still the 19 MB encode = `showcase_discord.mp4`) into the README on github.com (an inline player needs a user-attachments URL; the README
  links the release asset until then); a save made with every mod on loaded in the vanilla exe.
- Seen while recording: a live device Reset inside the pause menu (Aspect Ratio row) leaves the pause background black
  until the menu closes (the blurred scene RT is not redrawn) — open.
- Releasing a mod: [M] CLAUDE.md.

Notes:
- Owner checks: S4–S8 layouts (display, widescreen HUD, free camera, first person, wardrobe) signed off by play on
  cutestation, with the tweaks made since (owner 2026-11-28); S14's rows (deal result, ledger card, trip rows, order
  tracker + Notebook) look good (owner 2026-11-28). S10.2 high refresh: owner-confirmed smooth (2026-11-27).
- Dashboard: `examples/dashboard` (a loader example) is installed by win_install too (`EXAMPLES`); F10 shows it.
- Pause-menu entries are still unbuilt (the wardrobe used an Options page) — pick up if a later mod needs one.
- Widescreen: black rectangles at the shop's corners at 854×480 fill (pre-existing, seen in S10's sheets; likely the
  diorama's edges beyond the 4:3 view) — look at it with the owner's eyes before S12's showcase.

## S11 notes (reference)
- Overlay cost: built once per game frame, exe-section reads without a syscall (S11.1); a mod reading heap
  memory per frame still pays a `VirtualQuery` per read — look at the loader window's `overlay` line first.
- Each binding's addresses + evidence: ENGINE-MAP "World bindings (S11)"; new retail facts: openrecet
  `docs/findings/probes/mod-loader-s11-bindings.md`.
- `tests/mods/w_probe` = the quickest look at what the bindings see over any movie.

## S10 notes (reference)
- Interpolation lives below the game: `interp_draws()` shows each draw's match / lerp flags; `interp_shots` gives
  real k-1 / α 0 / α 0.5 / real k pictures under lockstep (census mode); the pump never runs under lockstep.
- A draw not matching = it snaps (2D, new / vanished objects, camera cuts). Matching keys: `core/interp.c` `add_draw`.
- Windows numbers: `tools/win_steam.py TAG --mods interp_probe …` (TESTING "Commands (S10)").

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
