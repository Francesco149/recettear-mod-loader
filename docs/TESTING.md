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

- `tools/rml up R … --ini option.pad18=51 [pad=recommended]` — recet.ini keys for the run (`pad=recommended` = the
  launcher's recommended pad layout).
- Pads: `tools/pad/xpad.py serve /tmp/xpad.fifo` (start it BEFORE `up`: retail enumerates joysticks once), then
  `echo 'hold START' > /tmp/xpad.fifo`, `axis RX 32767`, `press R3 200`, `quit`.  Wine sees it as XInput pad 0 and a
  DirectInput pad (A B X Y LB RB View Menu L3 R3 = buttons 0..9).  Retail's own pad reads need a live poll: `--record`
  (a `--movie` replay owns the mask); XInput (`mod.input.gamepad()`) works in either.  A `--save @fresh` run without
  lockstep parks at frame 0 under Xvfb (inactive window).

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


## Commands (S4)

- `tools/rml up R --cfg width=854 height=480 aspect=fill [hud=0..100] [fullbg=auto|pillar|cover|stretch] [clip2d=0]` — widescreen
  (core/gfx.h, core/wide.h); `aspect=16:9 | 21:9 | 2.39 | fill | 4:3` (4:3 = retail, the default).
- `tools/rml test R tests/lua/wide.lua` — wide geometry, retail's 4:3 view globals, Hor+ projection (`m11/m00` =
  aspect), the 2D remap (5 checks; needs an output wider than 4:3). `gfx.lua` / `hooks.lua` also pass wide.
- `tools/rml lua R 'return mod.screen.draws(nil, true)'` — the previous frame's 2D quads by texture (virtual
  640×480, action C/S/L/R): the inventory behind `profiles/en-1.108/hud.txt`. Iterate on a table without a rebuild:
  `rml_hud.txt` in the run's game dir + `mod.screen.reload_hud()`.
- `tests/mods/wide_inv` + `frames.txt` (frame per line, or `every N`) — shot + `inv_<f>.txt` per frame of a movie;
  `tools/sheet.py OUT.png IMG…` — contact sheet. The S4 gate set: 23 frames over day2-shop, dungeon0-wipe,
  pause-encyclopedia, pause-equip-dungeon, town-rounds-week3, tear-menu-pages, title-options at 640×480 / 854×480 /
  1120×480 (sheets under `/mnt/ephemeral/recettear-mod-loader/s4-sheets/`).
- `tools/rml det market-buy-display --end-at 1640 --cfg-a width=640 height=480 --cfg-b width=854 height=480
  aspect=fill` — widescreen is render-only (`tests/lockstep/env-size.txt` masks the render-state fields when the
  sides' cfg differ).
- 854×480 (view 640×480, offset 107) is the fast wine size: ~25 fps per run on llvmpipe; 7 runs in parallel fit.


## Commands (S5)

- `tools/rml up R --save @fresh --mods ui_demo --cfg width=854 height=480 aspect=fill` + `tools/rml test R tests/lua/ui.lua`
  — the native UI kit from the pad (title Options) + live graphics apply (15 checks). `tests/mods/ui_demo` = an 8-row
  page (choice / toggle / greyed / button; scrolls).
- `tools/rml up R … --modcfg display.aspect=fill display.scale=2` — seed `rml_mods.cfg` (a mod's saved settings).
- `tools/rml lua R 'return {mod.gfx.apply{aspect="4:3"}}'` then `mod.screen.resets()` — a live change lands on the next
  Reset (a few frames); `mod.gfx.wanted().pending` is false once applied.
- Pause Options from a live run: `tools/rml lua R 'require("ffi").cast("void(__cdecl*)(void)",0x45337b)()'` (= ESC) then
  `tools/rml tap R "D .*8 D .*8 A .*40"` (house pause list: Items · Encyclopedia · Options).
- `rml det` masks retail's 2D quad array `0x605208..` when the two sides run different mods (`tests/lockstep/env-draw.txt`):
  a mod that draws 2D leaves different vertices there.

## Commands (S6)

- `tools/rml up R --movie market-buy-display --end-at 1640 --mods free-camera` + `tools/rml test R tests/lua/camera.lua` — the
  camera binding + free camera from the shop's free roam (20 checks; keys / mouse / wheel posted to the window).
- `tools/rml det market-buy-display --base cam_det --mods cam_det,free-camera --end-at 1640` (and `day2-shop --end-at 4300`:
  customers + counter) — free active, unrotated, == vanilla. `tests/mods/cam_det` presses Button 4 at the first house
  tick and asks for `free` 30 ticks later on both sides; its log lines show every mode / active / stage-class change.
- `rml up` starts `rml_mods.cfg` from `--modcfg` only; `--keep-modcfg` keeps the run dir's (restart persistence).
- Live: `tools/rml lua R 'mod.game.camera.set_mode("free"); free_camera.yaw = math.rad(90); return 1'` (`free_camera` =
  the mod's state: yaw / dist / height / help).

## Commands (S7)

- `tools/rml up R --movie tear-menu-pages --cut 195 --mods free-camera,first-person [--cfg width=854 height=480 aspect=fill]`
  + `tools/rml test R tests/lua/first_person.lua` — the first-person mod from the shop's morning (25 checks: cycle, eye,
  hide, FOV / near, look, facing, Tear by click, menus, W, Tab, door). `--cut F` = the movie's input only up to F
  (`--end-at` doesn't stop a replay).
- `tools/rml up R --movie market-buy-display --cut 1640 --mods free-camera,first-person …` + `tests/lua/fp_display.lua` —
  a table's display menu + the counter by left click (9 checks).
- `tools/rml up R --movie day2-shop --mods cam_det,free-camera,first-person --modcfg cam_det.mode=first_person` — first
  person through the shop opening (diverges from the movie by design: FP writes the facing).
- Live: `tools/rml lua R 'first_person.yaw = 1.0; first_person.pitch = 0.2; return 1'` (`first_person` = the mod's
  state: yaw offset / pitch / free / captured).

## Commands (S8)

- `tools/rml up R --save @fresh --mods wardrobe --cfg width=854 height=480 aspect=fill` + `tools/rml test R tests/lua/wardrobe.lua`
  — the Wardrobe page from the title Options, presets / region edit / Button 3 hue / Reset All, the resident field sheet's
  texture hash (Original = vanilla), a device reset (16 checks). Leaves `wardrobe.preset = Forest` saved.
- Restart: `tools/rml up R --save @fresh --mods wardrobe --keep-modcfg …` then
  `tools/rml lua R 'return {wardrobe.cfg.get("preset"), mod.assets.hash("bmp/chr/chr00.bmp")}'` = the test's Forest hash
  (`--keep-modcfg` now really keeps the run's `rml_mods.cfg`: `up` rebuilt the run dir first).
- Vanilla texture: `rml up R --mods hello …` + `mod.assets.hash("bmp/chr/chr00.bmp")` — the same value as the wardrobe at
  Original (`876e9c9d 512x1024 f21` on en-1.108).
- `rml det market-buy-display --mods wardrobe --modcfg wardrobe.preset=Midnight --end-at 1640` — render-only.
- Scenes: `tests/mods/wr_shots` (a shot whenever one of Recette's pictures is drawn in 2D) with `--movie
  day1-tutorial-to-day2 | pause-encyclopedia | tear-menu-pages --pace turbo --mods wardrobe,wr_shots --modcfg
  wardrobe.preset=P`; the field sheet shows in any shop shot.
- Authoring (offline, no game): `make -C tools/librecolor` (core/recolor.c + imgfile.c as a host .so) and
  `../recettear-mods/tools/wardrobe/wardrobe.py --src <extracted data> overlay|sheet|lab` — the exact kernel the loader runs.
  Live in a run: `tools/rml lua R 'return wardrobe.apply{hair="#20c040"}'` (slots reloaded).

## Commands (S10)

- `tools/rml up R --save 5816458d --cfg width=854 height=480 aspect=fill fps=144 vsync=off`, `tools/rml tap R "A .*90 A
  .*90 A .*120"` (title → the shop), `tools/rml test R tests/lua/interp.lua` — high refresh in free play (10 checks:
  present rate = fps, 60 ticks/s, α vs the clock, matched draws / no conflicts, replay at α 1 = retail's frame bytes,
  fps 0 ↔ N live, after a device reset). No lockstep: the pump runs on the real clock (`rml det` runs don't replay).
- `tools/rml test R tests/lua/interp_late.lua` (same run; `--mods free-camera,first-person` optional) — the late view
  (S10.1): a test camera mode's `late()` at offset 0 = retail's bytes, an offset turns the picture, once per refresh.
- `tools/rml det market-buy-display --end-at 1640 --cfg-b fps=165 interp_census=1` — recording on is render-only.
- `tests/mods/interp_shots` + `frames.txt` with `--movie S --pace turbo --cfg … interp_census=1` — real k-1 / α 0 /
  α 0.5 / real k pictures per listed frame (interpolation quality; a1 must equal real k).
- `tools/win_steam.py TAG --mods interp_probe --secs 40 --cfg display=exclusive width=1920 height=1080 refresh=144
  vsync=on fps=auto` — the real GPU; `tests/mods/interp_probe/seq.txt` (rd-style taps, gitignored) walks the shop;
  `interp_probe:` lines in the fetched rml.log = presents/s, ticks/s, interval mean / sd / max, α coherence, and
  **shown step** (the moment on screen per present: must be one period, sd ≈ 0 — the smoothness number, S10.2);
  `--modcfg mod.k=v` seeds rml_mods.cfg (e.g. `display.fps=60 display.display=exclusive` → the stock 60 Hz switch).
- Pause blur vs 60: `rml up R --save 5816458d --cfg … fps=144 vsync=off` (and `fps=60`, and `interp_offscreen=1`), into the
  shop, `rml lua R 'require("ffi").cast("void(__cdecl*)(void)",0x45337b)()'` at a fixed tick (`rml wait R 'mod.tick() >= 800'`),
  `rml shot` 300 ticks later: the pictures must match (S12.2). `mod.gfx.interp_passes()` / `interp_cmds()` show a frame.
- Replay artifacts: `rml up R --movie dungeon0-wipe --pace turbo --mods interp_scan --cfg width=640 height=480
  interp_census=1` (200 consecutive dungeon frames: real + α 0.5 replay; `--modcfg interp_scan.from / skip / count`), then
  `tools/interp_scan.py <run>/mods/interp_scan --sheet OUT.png` — pixels where the replay matches neither neighbour, worst
  frames as real k-1 | replay | real k crops (moving sprites show up too: LOOK at the sheet).
- Off-screen effects per scenario: `--mods rt_census` → `rt_census:` lines (wobble / crossfade / capture start + length).
- Live: `tools/rml lua R 'return mod.gfx.interp()'`, `mod.gfx.interp_set{fps=165}`, `mod.gfx.interp_draws()`.

## Commands (S12)

- `nix develop .#launcher --command cargo test --manifest-path launcher/Cargo.toml` — launcher core (42; reads the real
  `../recettear-mods/registry.json`, `loader.toml`).
- `tools/release.py` — builds core + launcher, writes `build/dist/recettear-mod-loader-<ver>{/,.zip}`.
- `tools/win_launcher.py TAG [--mods a,b] [--cfg k=v …] [--keep]` — the release on a clean copy (`C:\rml-clean`) on
  cutestation: registry + mods served from maximus over HTTP, the launcher's `--smoke --install … --proxy --launch`,
  then `out/smoke.txt`, `rml.log`, `files.txt`, `save_before/after.txt` (must be equal).
- [M] `tools/registry/registry.py --check` — registry.json matches the mods.

## Commands (S11)

Each binding file runs beside a probe scenario's replay (start the test right after `up`: it watches from the first
ticks). Lanes of ≤ 3 runs at once on maximus (RAM).
- `rml up R --movie market-buy-display --cut 1640` + `tests/lua/world_static.lua` (26: items, inventory, shop, news,
  calendar, customer records, audio names, binding list) — and `--mods dashboard` + `tests/lua/dashboard.lua` (6).
- `--movie buy-35pct-accept` + `world_haggle.lua` (9: the Guildmaster's Taiyaki sale, ask / base / target, gold,
  BGM, `play_bgm`, `override`).
- `--movie guild-sell-expansion` + `world_guild.lua` (7: modes, options, sale, expansion, tier).
- `--movie dungeon0-wipe` + `world_dungeon.lua` (6: scripts, floor, actors, leader, BGM).
- `--movie intro-dialogue-lines` + `world_dialog.lua` (4: lines on screen; it presses A after the movie's f320).
- `--movie pause-encyclopedia --end-at 1990` + `world_enc.lua` (6: page, completion, seen flags = page count).
- Any scene + `tests/lua/ui_imgui.lua` (14: mod.ui panels / windows).
- `tests/mods/w_probe` logs every binding's view on change (`[w]` lines in rml.log) — what a new scenario shows.
- Reads are render-only: `rml det market-buy-display --end-at 1640 --mods w_probe` IDENTICAL.
- Overlay cost on the real GPU: `tools/win_steam.py TAG --mods interp_probe,dashboard,ui_perf --secs 45 --cfg
  display=borderless vsync=on fps=auto` → `ui_perf:` lines (build / mods' Lua / draw ms, per second) beside
  `interp_probe:` (presents/s, ticks/s); `--dll PATH` runs another build's d3d8.dll (A/B). Live: `mod.ui.stats()`.

## Commands (S13)

- `tools/rml up R --save 64d43650865f --mods store_demo --cfg width=854 height=480 aspect=fill` + `tools/rml test R
  tests/lua/store.lua --timeout 300` — mod.config (presets, generated page, per-save scope), mod.store through retail's
  own save / load (slot 19 → pause → save slot 20 → title → Continue; a broken checksum = stale), the pause menu's mod
  entry (35 checks). `tests/mods/store_demo` = a settings page + a pause page.
- `tools/rml up R --save 64d43650865f --mods rebalance …` + `tools/rml test R tests/lua/rebalance.lua` — the mod's
  settings page, the ledger rows against the bank, the banner predicate.
- `rml tap` returns before its taps have played: `sleep` (or `rml wait`) before reading state.
- Mod data of a run: `<run>/rml_saves/slot_NN.txt`.
- `tools/rml up R --movie shop-session-week3 --cut 3500 --mods rebalance …`, `tools/rml wait R 'mod.lockstep.frame() >
  3520'`, `tools/rml test R tests/lua/rebalance_banner.lua` — the banner on a customer request (5 checks).
- `tools/win_steam.py lbl --mods label_shots --secs 25 --cfg width=1280 height=960` — painted label styles with the
  Windows faces (`out/label_shots.bmp`); wine substitutes the faces.

## Commands (S14)

- `tools/rml up R --movie shop-session-week3 --pace turbo --mods rebalance,deal_log …`, `tools/rml wait R
  'mod.lockstep.frame() > 8950' --timeout 600`, `tools/rml test R tests/lua/world_deals.lua` — `customers.on_deal` over
  a whole session (12 decisions), toasts, the mod's deal line + history (21 checks). `tests/mods/deal_log` = every deal
  and every morning's orders in rml.log (`[deal]` / `[morning]`): the quickest look at any shop movie.
- `tools/rml up R --movie order-deadline-missed --pace turbo --mods rebalance,deal_log …`, wait `> 10300`,
  `tools/rml test R tests/lua/world_orders.lua` — order slots, the morning event at retail's countdown frames, reminder
  lines, the tracker's lines + page rows (12 checks).
- `tools/rml up R --movie town-rounds-week3 --cut 392 --pace turbo --mods rebalance …`, wait `> 450`,
  `tools/rml test R tests/lua/world_time.lua` — `mod.game.time` on the map after one stop, the map draw pass, the mod's
  trip line (12 checks; it pokes the owed flag / period / cursor and puts them back).
- `tests/mods/time_log` — every change of period / owed stop / scene (`[time]` lines); `--modcfg time_log.owe_at=F`
  sets the owed flag at frame F (a dungeon exit with a stop owed without playing one).
- `rml down` takes ONE run name. In zsh an unquoted `$C` holding several `--cfg` words is one word: put the gate
  commands in a bash script.


## Commands (S15)

- `tools/rml up R --movie newgame-plus --cut 1135 --pace turbo`, `tools/rml wait R 'mod.lockstep.frame() > 1140'`,
  `tools/rml test R tests/lua/save.lua --timeout 400` — `mod.game.save` 1.14 after a New Game +: the run, `free`,
  `on_picker` on the pause Save page (001 → 007), `on_overwrite` (our two lines on 006, cursor on No; this game's own
  file = retail's box), a save names the run, Exit → no run → Continue 007 = the same run (20 checks). No mods: the
  test registers its own handlers (a mod loaded with handlers answers first).
- `tools/rml up R --movie ending-week5-paid --cut 54000 --pace turbo`, wait `> 54010` (`--timeout 3000`: the slowest
  replay here), `tools/rml test R tests/lua/save_ending.lua` — the ending's "Save the game?" → picker: `on_picker`
  where = ending, the Endless save lands where the handler said, file 001 stays empty.
- Picker cursors / the box are player-facing state: a movie that saves a NEW game (newgame-plus) replays differently
  with the rebalance mod's Save Protection on (its presses start from another file) — det it with
  `--modcfg rebalance.save_protection=false`.

## Commands (S16)

- `tools/rml up R --movie market-buy-display --cut 480 --pace turbo --mods rebalance`, `tools/rml wait R
  'mod.lockstep.frame() >= 480'`, `tools/rml test R tests/lua/classic_rest.lua` — `items.stats` against the rule on
  every gear record (+0 / +3), `stats_text`, `items.on_window` + `on_draw(fn, "guild")` counted over 30 drawn frames,
  `news.text` / `active()` and the mod's news lines (14 checks).
- `customers.limit()`: `tests/lua/world_deals.lua` (S14 command; `deal_log` snapshots `limit()` in state 15 onto each
  event): over ⇔ retail's over-budget answer on all six request decisions, the third offer's lower budget, the mod's
  per-customer miss memory (24 checks).
- Looking at the rows: `--modcfg rebalance.budget_hint=always` on shop-session-week3, `rml wait R 'local c =
  mod.game.customers.current() return c and c.state == 6 and (mod.game.customers.limit() or {}).over'` (f6058, the
  Shell Chestpiece request) then `rml shot`; the map news on `town-rounds-week3 --cut 392`; the Market menu on
  `market-buy-display --cut 320` (f373); the stat line on `market-buy-display --cut 480`.


## Commands (S17)

- Combo + late pickups (no mods; the test registers its own handler): `tools/rml up R --movie MOVIE --pace turbo`,
  `tools/rml lua R 'CASE = "C" return 1'`, `tools/rml test R tests/lua/combo_late.lua --timeout 1500` — MOVIE / C:
  request-refused-nothing / nothing, buy-lowball-walkout / lowball, order-return-incomplete / incomplete,
  shop-session-week3 / week3, order-late-pickup / late.
- Text + events: `tools/rml up R --movie tear-menu-pages --pace turbo --mods rebalance --modcfg rebalance.combo_keep=false
  rebalance.late_orders=false`, CASE "lecture" (`tests/lua/text_events.lua`); `--movie week5-gameover`, CASE "loop".
- Dungeon: `tools/rml up R --movie dungeon1-charme --pace turbo --mods rebalance --modcfg rebalance.combo_keep=false
  rebalance.late_orders=false`, `tools/rml test R tests/lua/dungeon_hud.lua --timeout 12000` (≈ 45 min under load;
  pictures `<run>/dh_*.bmp`).
- Movies recorded without the sim rows replay differently with them on: test / det other rows with
  `--modcfg rebalance.combo_keep=false rebalance.late_orders=false` (+ `skip_seen=false honest_tutorial=false` for det).
- Render-time reads (projection, labels) only make sense inside a draw pass: take them in `on_draw(fn, "dungeon")`.

## Commands (S18)

- Gear (any house save; with `--mods rebalance` it also checks the mod's policy): `tools/rml up R --save 64d43650865f
  [--mods rebalance]`, `tools/rml test R tests/lua/gear.lua --timeout 900` — retail's `0x460b93` on 400 crafted states vs
  the mirror. `tests/mods/gear_log` = every want / equip of a movie in rml.log (observe only).
- Debt: `tools/rml up R --movie payday-week2-paid --pace turbo --mods rebalance --modcfg rebalance.combo_keep=false
  rebalance.late_orders=false rebalance.gear_upgrades=false rebalance.skip_seen=false`, CASE "debt"
  (`tests/lua/debt_trips.lua`); extension: `--movie gameover-loop-dungeon0` (+ `rebalance.autosave=false`), CASE
  "extension" (gold set to 25,000 when the week-2 summary starts); trips: `--movie dungeon1-run` + `rebalance.short_trips=true`, CASE "trips" (≈ 45 min).
- Discard: `tools/rml up R --save 64d43650865f --mods rebalance`, `tools/rml test R tests/lua/discard.lua`.
- Window table: no played save reaches tier 2 — `tools/rml up W --save 64d43650865f`, continue into the house
  (`tools/rml tap W ".*60 A .*90 A"`), `tools/craft_tier.py W 2 OUT.dat` (retail's own re-layout `0x4864fd`, written
  into slot 19); then `tools/rml up R --save OUT.dat --mods rebalance`, `tools/rml test R tests/lua/window_table.lua`.
- Fusion: `tools/rml up R --movie guild-fusion-confirm --pace turbo --mods rebalance --modcfg rebalance.fusion=best|plain
  …`, `tools/rml lua R "POLICY = 'retail'|'plain'"`, `tools/rml test R tests/lua/fusion.lua` (adds a Slime Liver+0 beside
  the movie's +2: retail takes the +2, plain the +0; consumed = the plan). The box is up at f701 (`--cut 690` to look).
- Drops / heal: `tools/rml up R --movie dungeon1-run --pace turbo --mods rebalance --modcfg rebalance.completion=x3 …`
  + `tests/lua/drops.lua`; `… rebalance.quick_heal=true` + `tests/lua/quick_heal.lua`; boss drops: `--movie
  dungeon2-25f-crown-kill … rebalance.boss_drops=true`, `rebalance.last_boss_drop` / rml.log `[boss]` at the end.
- Insurance: `--movie dungeon1-run … rebalance.insurance=true`, `tests/lua/insurance.lua` (forces a defeat on the first
  floor: no recording has one).
- Boss retry (API 1.19): `tools/rml up R --movie crown-slime-wipe --cut 36200 --pace turbo --mods rebalance --modcfg
  rebalance.boss_retry=true`, `tools/rml test R tests/lua/boss_retry.lua --timeout 3600` (the real crown-slime wipe at
  f36152; ~40 min under wine).
- Movies with the sim rows on replay differently: det / other tests with `rebalance.gear_upgrades=false` too.

## Commands (S20)

- First-time setup (API 1.20): `RML_STEAM=$PWD/tests/fixtures/steamlib tools/rml up R --mods
  setup_demo,setup_fail,setup_nosteam,setup_nosteam1,setup_list --cfg setup_trust=setup_demo,setup_fail,setup_list`,
  `tools/rml test R tests/lua/setup.lua` — setup.lua writes TGA / RLE TGA / BMP / text into `mod.data_dir` (mod.fs +
  mod.image), `setup.state`, mod.setup in setup.lua vs init.lua (no mod.store there), a failing setup (off, no state),
  missing Steam apps single + list (off, one log line, no dialog: those two are NOT trusted, so a dialog would hold
  bring-up and `up` would time out), a list's second app found (marker for all) → `mod.setup.source`, symbols still
  verified (25 checks).  `tests/fixtures/steamlib` = a fake Steam library (app 4242002 by appmanifest; 4242001's folder
  lacks the marker).
- `setup_trust = a,b | *` (rml_loader.cfg) is the headless consent: test-only, never shipped.  The real screens under
  Xvfb (drawn in the game window, `core/bootui.c`): `tools/rml up R --mods setup_demo --timeout 20` (times out: bring-up
  waits), then `DISPLAY=:N xdotool key --window $(xdotool search --name Recettear | head -1) y` (n / Escape = not now;
  Up + Return = the focused row; `xdotool mousemove X Y click 1` = a row; the failure screen: Return); a pad:
  `tools/pad/xpad.py` (`axis HY -1` / `axis HY 0` = D-pad up, `press A 150`; "[boot] pad" lines); `tools/rml shot R
  out.png --x` to look.  `bootscreen=0` = no loading screen (lockstep runs never have one); `[boot] +N ms` lines in
  rml.log time the start (N since the DLL attached).

- Custom content (S20): `tools/rml up R --movie dungeon0-wipe --end-at 1650 --mods spr_test,shot_frames` (frames.txt
  1600) — a packed sprite overlaid on Louie (chr 3): same frame as vanilla, sim identical; `--mods adv_test` — a variant
  on Louie selected in the guild list (`--cut 945`, then tap `B`: the leave path restores Louie's record / stats /
  sprite / labels and stores the variant's record).  `--movie dungeon1-run --cut 9300 --mods dng_test` (or
  `summoners,summ_map`) — a dungeon variant on Jade Way selected on the guild map; `mod.game.dungeon.warp(4)` = its 5F.
  `--movie guild-roster-8 --cut 1330 --mods summoners` + `mod.mem.write_i32(0x5c5a9c, ROW)`,
  `mod.game.adventurers.select(BASE, ID)`, taps `A …` / `U … A` / `A … A` = a guest departs (bag → map → floors).
- The summoners mod needs the SotES files: `--cfg setup_trust=summoners --modcfg
  'summoners.sotes_dir=Z:\mnt\ephemeral\opensummoners\game\enold\'` (setup ≈ 26 s under wine incl. the prebuild).
- Save stays vanilla with a guest out: select a variant in the guild, `mod.game.save.write(slot)`, then the saved bank's
  record (`save.bank_va(slot) + 0x2ceb0 + 0x6c·base`) == the base's own; the working bank keeps the guest's.
- Headless wine has no audio device: DirectMusic never comes up (`0x96430fc` = 0), so `audio.load_track` answers
  "audio not up" there; music is a Windows check.  `mod.media.to_wav` does work under wine (gstreamer WMA).

## Commands (S22 / S23)

- Guest movesets: `tools/summ/guest_trip.sh R BASE ID` (guild-roster-8 → hire → Jade Way 1F; the summoners setup needs
  the SotES files, as S20).  Then `tools/rml tap R A '.*8' A '.*12' A` (Arche's combo: 3 records), `'A*75' '.*60'`
  (charge → thrust), Sana `1` (Wind Cutter: 3 records of kind 81, velocity fanned), Stella = chr 28 with Caillou's SP
  row.  The script logs `REC` (state / tick / seq per tick) in the dev env.  Wait for the movie's cut frame before
  input (`mod.frame() > 1370`): its own input runs to 1330.
- Revert: `mod.game.adventurers.select(1, "stella")` / `select(1, nil)` → `0x437313` / `0x474b9d` 28 → 27 and the SP /
  skill rows back.
- Camp: `tools/summ/camp_map.sh R` (leaves the guild to the map; hides node 7 until the movie's input is over), then
  `D` ×3 from the guild reaches sel 7, `A` enters (scene 16, story scene 1), `A` through the lines → menu; `D A` =
  the gift (storage +1), `B` leaves (mode 8, `time.owed()` true, `0x45e377` back to 0xff000000).

## Commands (S24)

- `tools/summ/guest_trip.sh R BASE ID [UP]` / `camp_map.sh R`: `SUMM_CFG="width=854 height=480 aspect=fill"` adds
  loader cfg (one `--cfg` list: a second `--cfg` would drop `setup_trust`).  Both hide the camp's node until the
  movie's input is over.  With `UP=1` the first Catacombs visit stops on the bag screen's tutorial banner: `A .*40 A`.
- Frame-accurate move strips: a tick hook that calls `mod.screen.shot` while the party's state `0x56db048` ≠ 0, then a
  contact sheet (the game free-runs between `rml` commands, so shots taken between taps are not tick-aligned).
- Ice raised early: `2 .*40 2` (inside the cast) and `2 .*74 2` (from idle): record 97's timer `+0x98` jumps to 68,
  the state log shows one cast only.
- Load-thread guard: `mod.mem.write_i32(0x6a49958, 1)`, `mod.assets.reload(path)` → 0, `mod.assets.load(…)` → nil,
  "retail is loading", flag back to 0 in the same chunk; the log then has `[assets] 1 deferred reload(s) after the
  load`.  Exit Game inside the Catacombs under lockstep reaches the title either way (lockstep waits for the worker).
- Camp: story scene (cards at 4:3: x 43..257 / 383..597, y 64..298; the bubble from y 304), then the menu (host card,
  her bubble, `list_menu`); map hint with the cursor on Recettear.

