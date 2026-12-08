# Session plan

One focused session each; each ends with its gate green, a commit in the repo(s) it touched, HANDOFF.md
updated, and any new engine facts recorded in `../openrecet/docs/findings/`. `[L]` = this repo,
`[M]` = `../recettear-mods`. Hosts: **wine on maximus** = default (fast, headless-able, no RAM issue);
**cutestation** (`RHOST_WIN=win-wifi`) = real GPU / fullscreen / refresh-rate / feel checks; its RAM: memslammer
ran 2 h clean (2026-11-26) but opensummoners' long tests still failed there — assumed fine (owner 2026-11-26)
unless results look odd; then suspect the RAM first. **S9 image-model
bench = cutestation's RTX 5060 8 GB** (owner 2026-11-26: where the shortcut is; a realistic user GPU), not lame. The
shipped path must run on a user's PC.

**Publishing (owner, 2026-11-26):** neither repo is pushed / created on GitHub until the PoC mods work and
the showcase screenshots exist (S12).

| # | Session | Output | Gate |
|---|---|---|---|
| S0 ✅ | Design | both repos, DESIGN / ENGINE-MAP / SESSIONS / MOD-FORMAT draft, mod specs | owner review |
| S1 ✅ | Loader boots | [L] fork sotes core (`core/UPSTREAM.md`), `flake.nix`, `d3d8.dll` passthrough proxy, Direct3DCreate8 bring-up, edition hash (Steam + unpacked), LuaJIT + `examples/hello`, crash log, cfg; `tools/rml up/lua/shot/log/down` (wine, own prefix per run, Xvfb) | hello logs on BOTH exes under wine; title reached (screenshot looked at); no proxy ⇒ identical |
| S2 ✅ | Hooks, symbols, input, lockstep | [L] MinHook registry + E8 call-site redirect; `on_frame/on_tick/on_render/on_present`; `tools/symgen.py` from openrecet (vars.json, ledger, ENGINE-MAP) → `core/gen/recet_syms.c` with code hashes; `mod.sym`, `mod.mem`; WndProc input + pad filter; **lockstep clock** (hook `0x47be2f`) + `rml movie` (record/replay pad masks) + `rml det` (mod on/off state compare); [M] **unlock-menu** mod (first real mod) | `rml det` hello on/off identical; unlock-menu: fresh `@fresh` boot shows 8 rows; NG+ / Survival start per owner decision; a save from it loads vanilla |
| S3 ✅ | Graphics backend | [L] vendored d3d8to9 → D3D9Ex; `backend=d3d8\|d3d9`, `chain=`; display mode (windowed w/o menu bar / borderless / exclusive), resolution, VSYNC, pacing, render scale (SSAA incl. the RT textures), D24S8; device-reset survival; ImGui DX9 dev overlay (F10) on the snapshot pipeline | wine + cutestation: title / shop / dungeon screenshots at 1080p, 2× scale; alt-tab + mode switch in exclusive survive; `rml det` unchanged with backend d3d9 |
| S4 ✅ | Widescreen + HUD | [L] projection aspect (Hor+) via `0x4a3ee8`; 2D remap in the `0x404efc` family + hand-built fans; HUD anchor table (by texture path + virtual rect), full-screen backgrounds (stretch / pillarbox); RE: inventory of 640/480 sites (→ openrecet finding) | screenshots 4:3 / 16:9 / 21:9 of title, shop, counter, haggle, Tear's menu, guild, dungeon HUD, pause, encyclopedia — owner eyes; nothing clipped or misplaced |
| S5 ✅ | Native UI kit + Display Settings | [L] `mod.ui.native` (panel, list, value row, swatch, help box) on the game's quads + glyphs; page injection into title Options + pause Options, pause-menu entries; [M] **display** mod (Resolution, Display Mode, Frame Rate, Aspect, Backgrounds (fullbg: auto / pillarbox / zoom + crop / stretch), Render Scale, VSYNC, HD Textures, HUD Anchor) | page matches the reference screenshot's layout; every row applies live or on confirm; settings persist in `rml_mods.cfg`; controller-only navigation works |
| S6 ✅ | Camera API + free camera | [L] `mod.game.camera` (pose override after `0x441c3e`, yaw target, fov/near/far, billboard sync, stage-class/scene signals); [M] **free-camera**: extra entry in the Button-4 cycle (0 → 2 → free → [first person] → 0, bank dword stays 0/2), orbit/zoom/height (keys `[ ]` PgUp/PgDn Home/End Backspace, right-drag, pad Skill 1–5), help box; cinematics hand back to the game camera | `rml det` with free cam active but unrotated == vanilla; looked: shop from 4 angles; mode survives counter/customer events; owner feel check on cutestation |
| S7 ✅ | First person | [M] **first-person**: eye at Recette's head (RE head height → openrecet), mouse look (capture), WASD → camera-relative pad directions, left click = confirm, right click / Tab = menu, menus on WASD; own billboard + shadow hidden; near plane 0.1 + D24; FOV default ~100° horizontal (configurable 70–130); reticle + help box | interactions work: Tear, counter, tables, door, customers; owner feel check |
| S8 ✅ | Wardrobe | [L] asset layer transform + reload-by-path; [M] **wardrobe**: first-run segmentation of Recette's images (field sheet, standees, others found in S8's inventory) into 10 regions from **shipped rules** (colour clusters + per-image rects, no pixels); LAB recolour keeping shading; presets + hex; UI per the reference (pause-menu entry); live preview | contact sheet of every Recette image × 3 palettes — owner eyes; "Original" = byte-identical texture; recolour persists across restarts / scenes / device reset |
| S10 ✅ | High refresh | [L] interpolated presentation: per-tick snapshot of camera + party + actors + customers + billboard basis, render at α, restore; "Auto (refresh)" | 165 Hz on cutestation: smooth camera/walk, no speed change; `rml det` unchanged |
| S11 ✅ | Bindings breadth | [L] items, actors, customers/haggle, dialog/events, audio, guild, encyclopedia, news; dashboard mod; MOD-FORMAT complete | each binding has a test (`rml test`) on a probe save |
| S12 | Launcher + release + showcase (then FIRST push) | [L] launcher (sotes' Rust/egui, registry), installer flow; [M] registry.json, releases, README showcase with screenshots | install → launch → every PoC mod on a clean cutestation copy; vanilla save round trip |
| S13 ✅ | Rebalance + QoL: core API round 1 | [L] `mod.config` presets + generated Options page + per-save scope, `mod.store` (per-save data following retail's save / load / backup calls), pause-menu pages (one entry in retail's list), `mod.ui.native.on_draw`, customers `slot / reputation / budget / roster`; [M] **rebalance** 0.1.0: settings page with presets, 1.1 customer ledger, 1.6 buy / sell banner | `tests/lua/store.lua`, `tests/lua/rebalance.lua`; `rml det day2-shop --mods rebalance` |
| S14 ✅ | Rebalance + QoL: core API round 2 (the rest of Classic+'s information rows) | [L] `mod.game.customers.on_deal` / `combo`, `mod.game.orders` (slots, `on_morning`), `mod.game.time` (period, owed stop, `cost(dest)`), `mod.ui.native.toast`, `on_draw(fn, "map")`; [M] **rebalance** 0.2.0: 1.2 deal history, 1.3 deal result line, 1.7 trip time on the town map, 1.8 order reminders | `tests/lua/world_deals.lua`, `world_orders.lua`, `world_time.lua`; `rml det` day2-shop / shop-session-week3 / town-rounds-week3 `--mods rebalance` |
| S15 ✅ | Rebalance + QoL: save protection (4.12) | [L] `mod.game.save` 1.14: the run (id kept beside each save in its mod.store file), `last_slot / free / cursor / set_cursor`, `on_picker` (pause Save page, ending picker), `on_overwrite` (retail's box: text + default); mod.store built at the first safepoint with no mod installed; [M] **rebalance**: Save Protection row | `tests/lua/save.lua` (newgame-plus), `save_ending.lua` (ending-week5-paid), `rebalance.lua`, `store.lua`; `rml det day2-shop --mods rebalance` |
| S16 ✅ | Rebalance + QoL: the rest of Classic+'s information rows | [L] API 1.15: `customers.limit()` (retail's budget check on your price), `items.stats / stats_text / on_window` (gear stats as retail sums them; draw in the item box), `news.text` + `active()` text / rate / last_day, `on_draw(fn, "guild")`; [M] **rebalance** 0.3.0 (unreleased): 1.5 over-budget hint, 1.9 news on the map + Market menu, 1.10 stats in the item box | `tests/lua/classic_rest.lua`, `world_deals.lua`; `rml det day2-shop` / `market-buy-display --mods rebalance` |
| S17 ✅ | Rebalance + QoL: the rest of Classic+ and Rebalanced's friction rows | [L] API 1.16: `assets.load / free`, `customers.portrait / on_combo_break`, `orders.late_pickups`, `mod.game.text` (tuto records), `mod.game.events` (seen / loop / fast_forward), `dungeon.drops / bosses / boss_floor`, `camera.project`, `party.set_alpha`, `on_draw(fn, "dungeon")`; [M] **rebalance**: Notebook faces, 1.4 honest tutorial + first-time tips, 2.1 combo, 2.2 late pickups, 3.3 scene skip, 4.1 companions, 4.2 drop labels, 4.3 boss bar | `tests/lua/combo_late.lua`, `text_events.lua`, `dungeon_hud.lua`, `rebalance.lua`; `rml det day2-shop --mods rebalance` (sim / text rows off) |
| S18 ✅ | Rebalance + QoL: Rebalanced's selling / shop rows + the first options | [L] API 1.17: `customers.gear / can_wear / retail_equip / on_want / on_equip`, `debt.scale` (native, `mem.thunk`), `time.short_trips`, `inventory.discard_at_home`, `shop.fix_window_table`, `save.write / tag`; `ui.quad` centred outside `anchored()`; [M] **rebalance**: 2.3 no downgrades, 2.7 discard at home, 2.8 window table fix, 3.1 debt size, 4.8 autosave, 4.11 short expeditions; S17 owner fixes (Notebook face place, tip card, grouped reminders) | `tests/lua/gear.lua`, `debt_trips.lua`, `discard.lua`, `window_table.lua`, `autosave.lua`, `rebalance.lua`, `world_deals.lua`, `world_orders.lua`; `rml det day2-shop --mods rebalance` (sim rows off) |
| S20 ✅ | Custom content (owner 2026-12-07: a Fortune Summoners crossover as the proof of concept; reusable parts in core) | [L] API 1.20: first-time setup (`[setup]`, `needs_steam_app` lists, `mod.fs / steam / image`), `mod.game.sprites` (pack + overlay with retail's timings), `mod.game.adventurers` (variants on retail slots, own records in mod.store), `mod.game.dungeons` (variants on a base dungeon: enemylists, enemy records, skins, textures, music, own progress), `mod.assets.replace / extract / list`, `mod.image.text`, `mod.media.to_wav`, `audio.load_track / set_track`, `dungeon.warp`, `on_draw 'adventurers'`; [M] **summoners** 0.1.0 | tests/mods spr_test, adv_test, dng_test, summ_*; hooks 22/22, store 35/35; save stays vanilla with a guest out |
| S21 ✅ | Owner's summoners notes + strips shipping (2026-12-07) | [L] API 1.22: `mod.net` (setup downloads), `img:scale` linear, `adventurers.add` voices (hook `0x49933c`); [M] summoners 0.2.0 (flip, full-figure standees / framed busts, HUD faces from busts, SotES combat voices), wide-backgrounds 0.2.0 (strips from a GitHub release via setup); Deck: unlocked save in File 20 | guild + dungeon shots (wine), strips download from a local server, voice hook live |
| S22 ✅ | Guest movesets (owner 2026-12-07: "more interesting than reskinned stock adventurers") | RE done: openrecet probes/mod-loader-s21-adventurer-movesets.md. [L] `adventurers.add` `moveset = donor` (the two sprite-char bytes `0x437313` / `0x474b9d` per slot while the variant is out, donor SP / skill rows, sprite overlaid on the donor's char), then Lua move scripts (hook a move function / custom states over retail's anim, hit-record `0x44376a`, effect `0x447f4f` / `0x4147d5` calls) + SotES effect sheets; [M] summoners: Arche combo + charged fire thrust, Sana water / wind bolts, Stella on a sorceress donor with her own clips | each guest's moves live under wine (hit records, SP, no crash over a floor), owner feel check on the Deck |
| S23 ✅ | A SotES place in town (owner 2026-12-07: a location with dialogue, cutscenes, activities) | RE done: openrecet probes/mod-loader-s21-town-location-events.md. [L] town-map node 8 (`0x49de20` after-hook, layout `0x5fd5e4`, grid row 0, `mappoint.tga` label, select → unused place mode 16), `dialog.source` (script text hook `0x46de89`), assets.replace for new paths, `inventory.give` (`0x468d22`), choices over a held line; [M] summoners: the place (SotES background, the girls' standees + busts, scripted scenes on chosen days, an activity: trade / a gift / a small job) | node selectable + back to the map, a scene with 2 standees and a choice, saves stay vanilla (`rml det` + vanilla load) |
| S9 ✅ (2026-12-07, round 1) | HD textures + AI picture extension — **built last** (owner 2026-11-26); until then zoom + crop (`fullbg=cover`) and procedural frame extension (S4.2) | **tradeoff study first** (owner 2026-11-26): (A) an optional preprocessor the *user* runs on their own PC over their own assets — only options we can realistically ship (portable runtime, e.g. NCNN-Vulkan / ONNX-DirectML, any GPU vendor, CPU fallback, licence-compatible models, sane run time + disk) vs (B) a runtime upscale shader in the loader (texture-load-time or sampling-time: xBRZ / ScaleFX / Anime4K / FSR1-EASU-style) vs (C) hybrid; cutestation's RTX 5060 8 GB = test bench (owner 2026-11-26), not the shipping path. Then implement the winner: [M] `tools/hd/` (extract, colour-key → alpha, upscale, re-key, DDS → `mod_data\hd\`) and/or [L] shader path; [L] replacement keeping logical size, mips, sprite filter option | comparison sheets per category (sprites, standees, UI, backgrounds, mesh textures) for each option + run time / disk / VRAM / frame-time numbers on a typical PC — owner picks; then no seams / halos, UVs exact. **Wide-picture extension** (owner 2026-11-26, experiment after the HD pick): AI outpainting with a fixed seed, run by the *user* on their own assets (same preprocessor constraints as A), of the 4:3 pictures that are pillarboxed / covered / stretched today (title town `title_bg2.bmp`, event backgrounds `bmp/ivent/bg_*.bmp`, menu backdrops) → a real wide picture; deterministic = everyone gets the same picture; nothing derived ever shipped | per picture: outpaint vs cover vs pillarbox sheets at 16:9 / 21:9 — owner eyes; same seed ⇒ byte-identical output |

Order rationale: S1–S2 make everything testable and land the cheapest PoC (unlock-menu) on the real hook
path; S3–S5 are the graphics stack bottom-up (backend → geometry → UI to configure it); camera work
(S6–S7) needs S2's input + S3's depth; the wardrobe (S8) builds the asset layer the HD textures reuse; **S9 (AI
upscale + picture extension) is built last** (owner 2026-11-26: after S12's release; the zoom + crop mode stands in); S10
is research-heavy and last among the graphics items because nothing else depends on it.

## S25.1 (2026-12-08) — owner: wide backgrounds hidden by a saved "Pillarbox", the option's wording, a line at the right seam of the title at 1080p

- A Windows install that had `display.fullbg = pillar` saved from before the strips showed no wide backgrounds; and
  with strips "Zoom+Crop" / "Stretch" no longer described what was drawn.  → the strips are their own option
  (owner's second suggestion): [L] `mod.screen.widen_on` (API 1.26, loader 0.7.1) and a picture with strips is widened
  in every `fullbg` mode; `fullbg` now only says what happens to pictures WITHOUT strips.  [M] display 0.3.1: a **Wide
  Backgrounds** ON / OFF row under Backgrounds (live only when a mod registered strips; saved as `display.widebg`),
  Backgrounds' help reads "Pictures without a wide version" while they are on.
- Found on the way: over a widened picture in pillar mode the title's vignette frame stayed 4:3 (a white band at both
  seams): the HUD table's rules now apply in any mode on a frame that widened a picture (`g_widened`).
- The seam line: at 1080p the picture's last screen column (x 1679) was ~20 levels darker — bilinear against the texel
  beyond the picture's rectangle (the texture's padding); at the Deck's 1.67× it is fainter.  The strips now overlap
  the picture by half a texel + half a pixel on both sides (`widen_strips`).  wine 1080p: the column is level in
  pillar / stretch / auto.

## S25 result (2026-12-08) — the start: loading screen, setup screens, title line (loader 0.7.0, API 1.25)

Owner (2026-12-08, after S24 on the Deck: movesets feel good, backgrounds right, the Exit Game crash gone): no message
boxes for the first-time setup — a screen like the Deck launcher's, with the mouse too; a loading screen in place of
the frozen white 4:3 window (the start is sometimes abnormally long on the Deck, cause unknown); a mod loader line on
the main menu; then the showcase video with the summoners content and wide backgrounds everywhere.
- [L] `core/bootui.c`: every loader screen is drawn in the game's own window (gamescope shows one window per game).
  Before the device: GDI (one DIB, blitted); from CreateDevice to the game's first BeginScene: the same picture
  CopyRects'd to the back buffer + Present (no device state touched), pulsed from the wrapper's CreateTexture (≤ 10 /
  s, main thread).  The window procedure is subclassed once and passes through when no screen is up; the class brush
  goes black; `DisableProcessWindowsGhosting`.
- Loading screen: up 55 ms after bring-up starts (before the safe-boot poll), status per step ("Loading mods (3 of 8):
  summoners"), ends at the game's first BeginScene.  `bootscreen=0` off; never in lockstep runs.
- Setup screens (consent / progress / failure) replace `MessageBoxW` + the progress window: full screen in the
  launcher's Game Mode look (laid out for 1280×800, scaled), two rows, the cursor starts on **Not now**; mouse / touch
  (hover = focus, click), keyboard (arrows, Enter, Esc, Y / N), any XInput pad (D-pad / stick, A / Start, B; a button
  held at open counts after release; a second device's same press within 60 ms dropped).  The body text shrinks until
  the column fits.  Face: Segoe UI / Tahoma / Verdana / Arial, else the embedded Comic Relief.
- Bring-up order: `bring_up_early` (cfg, edition, enabled, loading screen, safe boot) → backend → `gfx_window_bringup`
  (the window at its final size BEFORE the mods scan, so the screens are drawn at it) → `bring_up` (Lua, mods + setup,
  sym_verify, lockstep, bgmloop, executor) → `gfx_bringup_late` (interp, pace) → `wide_install`.
- Title line: "Recettear Mod Loader 0.7.0" + "N mods loaded", bottom left of the title (ui.lua's title render post;
  the UI kit is now built at the first safepoint even with no mod, except in lockstep runs without one).  `watermark=0`.
- `[boot] +N ms: …` lines in rml.log (N since the DLL attached): every status, "symbols verified", "music fix ready",
  "device created", "the game's first frame".  **Measured:** the music-loop fix's `DirectSoundCreate8` at bring-up
  takes 6.6–7.2 s under wine on maximus (no audio server answering), ~0 ms on Windows (cutestation first frame at
  +1.4 s).  The Deck's long starts are not explained yet: its old logs have no times — read the `[boot]` lines of the
  next slow start (candidate: that DirectSound open when PipeWire is slow to answer).
- Gates (wine): setup.lua 25, hooks 11, gfx 14, wide 5, ui 17; `det title-options --mods display,ui_demo` IDENTICAL;
  consent by mouse, keys and a uinput pad; the summoners setup behind the progress screen; failure screen.
  cutestation (Steam exe, borderless 1080p, fps=auto): consent screen, loading screen → title.
- Open: not seen on the Deck yet (the owner was playing): the screens under gamescope (the game window is Proton's
  4:3 until `gfx_window_bringup` — 55 ms..~0.4 s), the pad there, touch.  The dots do not move while a single call
  blocks (the DirectSound open); exclusive fullscreen not looked at.

## S24 result (2026-12-08) — summoners polish: the Exit Game crash, real attack clips, the camp as a guild-style place (API 1.24, summoners 0.4.0)

Owner (2026-12-07, after playing 0.3.0 on the Deck): the camp label's plate is see-through behind the text; a hint +
arrow from Recettear to the camp; framed, smaller portraits for everyone (Recette / Tear too), high enough that the
bubble never covers them; the SotES background widened like the others; the camp menu like the guild's; Arche looks
stuck in a parry while attacking, Stella's attack is a taunt (keep it for charging); raise the ice crystal early by
pressing again; use more of the poses; Exit Game inside the Catacombs crashes every time.
- Crash: the Deck's `rml.log` had it twice — `[assets] reload bmp/hpmp_base.tga: … slot empty`, then an AV in retail's
  archive decompressor `0x4349e5` under our reload.  Retail's CRT is single-threaded; the variants' revert at the title
  called its loader while the title's load ran on the worker.  [L] `assets_reload` queues while nowload `0x6a49958` /
  `0x6a49960` is set (run on the first tick after), `assets.load` refuses then.  Not reproducible under lockstep (it
  waits for workers); the guard itself is tested with the flag forced.  Owner check: Exit Game in the Catacombs on the Deck.
- [L] sprites `extra` (whole clips with their own timing in free LUT rows), adventurers `anims` (pose of a retail move:
  rec +0 vs +20), `on_skill`, `m.records / charge / flag`, `m.anim(name, restart)`; `img:blit 'blend'`;
  `ui.native.list_menu / hand`, text op `'add'`; town `wide`, `layout`, `on_map`; `widened()` left / right / rect.
- [M] Arche: slash 104–108, rising slash 160–164, turn-and-lunge 168–172, charge 146 / 147 (sword drawn back), thrust
  112 / 113 / 117–119; Louie's skills drawn as her somersault (136–142) and a wave slash.  Timings unchanged (owner: the
  combo feels fine).  Stella: dagger 104–108, charging = the eyes-shut pose 144–146 (the old "attack"), throw 64–67,
  book chant 80–84, a pose per spell.  Sana: staff 65–71, book, point, poke, twirl, bow.  Ice (record 97): the skill
  key again raises the crystal where the marker is — during the cast (Lua wrapper) or from idle (`on_skill`, no recast).
- [M] camp: every speaker is a framed 214×234 card (busts ×1.25 on their own beige; Recette / Tear cut from retail's
  standees), at face height; the menu = host card + her line in retail's event bubble + `list_menu`; map label
  blended; the hint under Recettear's plate + an arrow at the camp's; widescreen = `strips\camp_L / R` when shipped,
  else the picture's own outer columns mirrored and softened (made on the user's PC).
- Open: painted strips for the camp (the widebg recipe) need ComfyUI on lame / ampere — both were serving an LLM, not
  switched (owner's call).  21:9: the cards' spread there is unchecked.  Engine facts: openrecet
  `docs/findings/probes/mod-loader-s24-polish.md`.

## S22 + S23 result (2026-12-07) — guest movesets, the Summoners' Camp (API 1.23, summoners 0.3.0)

Owner (2026-12-07): build movesets + the custom area; the Catacombs hint right over Jade Way; camp jokes about the
SotES girls only moving sideways (no sprites for the other directions).
- [L] `adventurers.add` `moveset` (donor chr through the two chara→chr switch arms: imm32 `0x437313..56` / imm8
  `0x474b9d..c0`, Louie's arms = `jmp rel8` to the donor's), `moves` (Lua tick scripts in place of a state function;
  hook busy ⇒ `m.retail()` reaches the trampoline), `hits` (spawn rules on `0x44376a`, `fan`).  Patches + SP / skill
  rows revert exactly (checked: Stella on → chr / sheet 28, SP {5,5,5,25,5}, 5 skills; off → 27 / Charme's rows).
- [M] Arche: own sword script on Louie's state 2 — 3-hit combo (A buffered from tick 2; 3rd = spin record 34), hold A
  after the first swing → charge (particles 99, ready flash at 40) → flame thrust (lunge, records 2 + 81).  Sana:
  staff / charged shot splash (145), charged shot ×3 fanned, skill 1 = Wind Cutter script (3 × 81 fanned) instead of
  Caillou's explosion (its fire is drawn by his skill code, a record remap kept it).  Stella: Caillou's moveset
  (`moveset = 2`), her sprite on chr 28, Caillou's skill icons copied into Charme's HUD row, Caillou's clips → her voice.
- [L] `mod.game.town`: node 7 → scene 16.  Live facts: the map init `0x49de20` runs on the stage-load thread (case 8 of
  `0x45293d`) — Lua hooks there never fire, so the node goes in from the engine tick; the select pre on `0x49e2fe` +
  mode 16 work end to end (bg lit via `0x45e377`, Z / leave → owed stop `+0x2ce08`, map).  Grid cell row 4 / col 1
  (Down from home; Up from the Chapel wraps there): row 0 would hijack Up from row 1 (retail wraps it to home) — a
  replayed movie walked into the camp that way.
- [L] `dialog.source`: redirecting the compiler's loose `fopen` (`0x46de1f`, engine thread) to `rml_iv\` works; no
  mid-function hook needed.  Argument-less keywords keep their colon (`skipon:`; a bare `skipon` = modal box).  Seen
  bytes restored after the script (header byte checked 0).
- [M] summoners 0.3.0 camp.lua: "Summoners' Camp" (SotES day forest bg 1971; standees from busts ×1.8 on retail
  standee paths only while the camp is open; nameplates in chrname cells 30–32), 7 story scenes (one a day, map label
  pulses when one is due), 10 chats, a daily gift (`inventory.give`), a menu over scene 16.  The Catacombs hint is a
  tag over Jade Way's marker (table `0x5c5ab4`).
- Test recipes: TESTING "Commands (S22 / S23)".  Not done: owner feel check on the Deck; SE full-figure art unused in
  scenes (busts give expressions).

## S21 result (2026-12-07) — the owner's summoners notes, strips from a release, an unlocked Deck save (API 1.22)

Owner notes (2026-12-07): Arche's left / right flipped; the guests need their own SotES combat voices; the guild
standee too big (full-figure art or smaller + framed); the combat HUD face pixelated; an unlocked save on the Deck;
movesets of their own (→ S22); a SotES place in town with dialogue / cutscenes / activities (→ S23); the wide strips
as a GitHub release the mod downloads on first run and on updates.
- Facing: retail's leaf `0x45a56f` folds 8 facings onto 5 banks, mirroring facings 0..4 (`{1,1,1,1,1,0,0,0}`);
  retail's sheets face LEFT in the side banks (Louie's down-left pose, Charme's), SotES frames face right → every
  summoners sprite (guests + monsters) packed with `flip`. Checked by `tests/mods/summ_face` (cached .spr on chr 3 /
  27 / 28) over dungeon0-wipe vs vanilla shots.
- Standees: retail's st_*.tga are drawn magnified (head + chest show; Louie's head top y 57, ~70 px). The SE's
  `sotesx_d2.dll` DATA 21003 (640×4320, the bonus game's ending panels on magenta: 1 Sana, 2 Stella, 3 Arche) gives
  full figures: keyed with a de-spill ramp, bilinear (`img:scale` filter linear, new), head-anchored. Old EN: the
  160×176 bust on a framed card. HUD face: the bust (panel cut, area-averaged to 70 px, AA circle) instead of the
  96 px pixel icon.
- Voices: retail plays loose WAVs (`bin/se/<NN><tag>/…/*.bin`) through one call `0x49933c(path)` (openrecet
  probes/mod-loader-s21-adventurer-voices.md) → [L] `adventurers.add{voices = {[retail path] = file | {files}}}`
  rewrites the path while the variant is applied (only existing files). [M] summoners maps each base's clips to roles
  (attack / crit / charge / skill / hurt / start / boss) and Recette's "Louie!" call to a silent clip.
- Strips: [L] `mod.net.get / download / sha256` (WinHTTP + BCrypt over FFI; redirects followed); [M] wide-backgrounds
  0.2.0 `[setup] version = "7"` downloads `SHA256SUMS` + files of the release `wide-backgrounds-strips-7` into
  `mod_data\wide-backgrounds\strips\` (a dev install's own `strips/` is copied); `tools/widebg/release_strips.py`
  packages (+ `--publish` = `gh release create`, owner's call). Tested under wine from a local http.server.
- Deck: `save.dat` File 20 (bank 19) = `824053720e01`'s unlocked game (8 adventurers Lv 40, 470,000 pix, dungeons
  through Lapis Ruins), header flag bytes OR-ed, last-slot index kept; original `save.dat.bak-2026-12-07` beside it.

## S9 result (2026-12-07) — wide backgrounds (outpainted strips) + HD textures (loader API 1.21)

Owner direction (2026-12-07): the wide-backgrounds mod **ships the strips** (not whole pictures); test several local
models on lame + ampere (both freed for it); HD upscaling as a one-click install that picks the best way per PC.
- [L] `mod.screen.widen(path, left, right[, rect])` (core/widebg.c + wide.c act W + d3d8_wrap): a full-screen 4:3
  picture (fullbg auto / cover) drawn centred, its strips beside it (the picture's own vertices / fade, clamped); a
  screen ≤ 15% wider than the strips stretches them. Scrolling pictures work (title_bg2: rect 0 0 640 840).
- [L] `mod.assets.hd(dir)`: UI / sprite loads of `<dir><path>.png` (N×) at N× texels, slot w / h restored (UVs).
- [L] `mod.proc.spawn / poll / kill` (core/proc.c): a hidden helper in a kill-on-close job.
- [L] `tools/hd` rml-hd: reads the user's archives itself (LZSS + bmpdata LZW + loose), keys / crops / dilates,
  Real-ESRGAN realesr-animevideov3 in-process via ncnn's C API (ncnn.dll 20261020, GPU self-tested, CPU fallback),
  incremental pack + manifest + progress / ETA. `stage.sh` = the mod's bin (20 MB incl. app-local MSVC runtime).
- [M] `wide-backgrounds` 0.1.0 (20 pictures, strips 16 MB, gitignored), `hd-textures` 0.1.0 (background build on
  first start, toast, reload when done; bin gitignored); `tools/widebg` (rounds, picks, README = the verdicts).
- Outpainting round (21 scenes): **MiniMax H3-Image masked** picked (continuous seams, in style); Qwen-Image-Edit
  masked a close second; Klein / free-canvas / t2i inpaint arms rejected (seams, style). Evening / indoor / map
  variants derived from the day picture (LUT + relight 0.75: same buildings); outdoor nights generated alone.
- Upscaler round: Real-ESRGAN animevideov3 ≥ Real-CUGAN se > waifu2x on labels / digits / standees. Numbers (bmp/
  minus bmp/chr, 522 pictures, 53 MP after cropping): RTX 5060 **51 s**, 382 MB; Intel UHD 630 ~4.4 s/MP (~7 min);
  CPU 20 threads ~64 s/MP. The 2022 realesrgan-ncnn-vulkan exe loses the device on the RTX 5060 (black output) →
  in-process ncnn. 32-bit address space under wine: 436 MB of 2 GB in an event scene (2× ARGB fits).
- Glyph text (fontdata.bin) is drawn 42·0.494·scale virtual px: ~1.1× magnified at 1080p, 1.5× at 1440p, 2.2× at
  4K — fine at 1080p; HD glyphs (hook 0x47cf22's D3DX upload, the fixed [1,1,41,41] / descriptor UVs allow a 2×
  texture) = follow-up for 1440p+.
- Gates: wide.lua 5/5, hooks.lua 11/11, gfx.lua 14/14, wardrobe.lua 16/16; `rml det town-rounds-week3 --end-at 1500`
  widebg_demo on/off and `rml det market-buy-display --end-at 1640` hd_demo on/off IDENTICAL.
- Hazard seen: `rml down --all` from a parallel session stops every live run in the shared `$RML_HOME` (three of mine
  died mid-test); long tests ran under `RML_HOME=/mnt/ephemeral/rml-hd/rmlhome`.
- Open (owner): how the strips ship (commit to recettear-mods vs release asset); MSVC runtime + ncnn.dll in the mod
  (20 MB in git) vs in the loader zip; sprite sheets (bmp/chr, pixel art) off by default; owner eyes on the picks.

## S20 result (2026-12-07) — custom content: the Fortune Summoners crossover (summoners 0.1.0, API 1.20)

- [L] setup system ported from sotes (agent): consent dialog, progress window, `mod_data\<mod>\`, `needs_steam_app` lists
  (Fortune Summoners has two Steam apps), `mod.fs / steam / image`; `setup_trust` = headless consent (tests).
- [L] `mod.game.sprites`: RGBA frames → 32×32-cell atlas + formdata block + LUT forms (retail's durations / markers kept:
  the sim is retail's); overlays wait for retail's idx parse `0x475270`; sheet via `mod.assets.replace`.  Two traps
  (openrecet probes/mod-loader-s20-custom-content.md): `0x438abe0` is a pointer; `0x47193c` reads into a w·h·8 buffer
  sized from the caller's w / h (a replacement's own size goes only to D3DX + the slot).
- [L] `mod.game.adventurers`: Left / Right in the guild list; labels / portrait / stats / sprite / record / HUD textures;
  the save write sees the base's record.  New adventurer ids are impossible (eight bank records, `0x7477e74[8]`).
- [L] `mod.game.dungeons`: Up on the guild map; enemylist sections, enemy records (`+0x24` char, `+0x44` size), skins,
  textures, music, own progress; the base's progress dwords put back; the last floor raises only the return portal.
  A summoned type must be listed in the floor's section (else retail's div-by-zero `0x45a742`).
- [L] names drawn from pictures (HUD cell of `item_win.tga`, banners, per-floor boss plates) → `mod.image.text` (GDI).
- [L] music: `mod.media.to_wav` (Media Foundation, dynamic) + `audio.load_track / set_track` (retail's loader object).
- [M] summoners 0.1.0: Arche / Sana / Stella on Louie / Caillou / Charme; the Tonkiness Catacombs (Jade Way 1F–5F:
  SotES slimes, bats, skeletons, ghosts, myconids; the Master Ghost on the pumpkin ghost's AI; catacomb textures; SotES
  battle music); setup v2 prebuilds everything behind the progress window (26 s under wine).
- Open: music not heard yet (no audio under headless wine: a Windows check); persona trip end after a real return
  portal not seen live (the defeat + guild-leave paths were); Stella's clip picks are a guess (owner eyes); the floor
  list shows Jade Way's best time; boss extras in Lua (phases / own spells) not built.

## S19.1 (2026-12-06) — owner: the insurance clip's defeat was forced + a slow-motion map; the custom boss bar → pin the game's own plate; the Pages video was artifacty

- [M] rebalance 0.4.1: Boss Health Bar = the game's own HP plate (`0x407cac`) kept on the boss (`0x438b904` = the boss
  hit last or the first alive, `0x438b908` ≥ 2 each tick after the intro; display only); the insurance payout toast
  at the map's bottom edge (y 462: at 120 it ran under the hand and the guild plate).
- Gate: `boss_retry.lua` 20 / 20 (+ "the game's plate pinned on the boss (no hit yet)" on the retried floor).
- Showcase: Insurance from a real wipe (`dungeon0-wipe --cut 2610`, `plan_ins.lua`: the bag filled once the party has
  fallen, the Apple kept, Ring / Spear / Longbow brought home); a gold change in that trip removes the movie's wipe
  (openrecet probes S19), so its fee is 0 and the fee piece stays dungeon1-run's. Quick Heal its own segment; no slow
  motion. Boss bar + retry clips on crown-slime-wipe with the stock plate. Site video = `showcase2_site.mp4` (45 MB
  720p60, ~6× the README copy's bitrate).

## S19 result (2026-12-06) — boss retry (4.4), loader 0.5.0 / API 1.19, rebalance 0.4.0

- [L] API 1.19: `mod.game.dungeon` `floor_end / hold_floor_end / snapshot / restore / reload_floor` (retail's own floor
  change `0x452f16` to the same floor), `mod.ui.native` `yes_no / yes_no_poll(mask) / yes_no_up` (retail's box
  `0x434def` / `0x434ed2`). Facts: openrecet `docs/findings/probes/mod-loader-s19-boss-retry.md`.
- Found: retail's edge word `0x73dddd4` reads 0 from `on_tick` — a box polled there never confirms; `yes_no_poll` makes
  the edges from `mod.input.mask()` and hands them to the poll. `0x438b1e8` is not reset by a same-floor reload, so the
  mod keys its floor-start snapshot on dungeon + floor only (a retry keeps it).
- [M] rebalance 0.4.0: Boss Retry (off everywhere): a defeat on a boss floor asks "Retry this floor from the start?" at
  floor-end tick 90 (the result screen held); Yes = restore + reload (bag, brought list, HP / SP, the chara record),
  No = the game's defeat from tick 117. Feature-detected (min_loader stays 0.3.0).
- Gate: `tests/lua/boss_retry.lua` 19 / 19 on `crown-slime-wipe --cut 36200` (the real crown-slime wipe f36152) — box held,
  Yes: same floor, HP 41 = the floor's start, bag + record identical, boss 180 / 180, party up after the intro; a second
  defeat answered No → the game's result screen as a defeat. Pictures `br_box` / `br_again` / `br_no`.
- Showcase 2 revision 3: segment `20b_rb_retry` (clip `CRETRY_retry`, `plan_retry.lua`); site: Boss Retry entry + table
  row, loader 0.5.0 / rebalance 0.4.0.
- Open: no human play check yet (real fight, retry twice, then No). Retrying from an earlier floor (any floor) is a
  policy switch away (the snapshot is per floor) if the owner wants it.

## S18 result (2026-11-29) — the owner's S17 notes, then Rebalanced's shop rows and the first options

- **Owner's S17 look** (cutestation): faces sat left of their frame — the face is a `bmp/ivent/*` standee and the
  widescreen table's standee rule P moved it; [L] `ui.quad` is now centred outside `anchored()` (a mod drawing a retail
  picture elsewhere must not take that picture's HUD rule). Five orders due ran the pink reminders off the screen → at
  most two lines ("3 orders due today: Louie, Woman, Man"). Tear's tip card: the plate faded before the text and the
  text sat off-centre in spare space → sized to its text, centred, one alpha for every piece, anchored left; looked at
  4:3 / 16:9 / 21:9 (wine). Owner confirmed: saying no keeps the combo, late pickups + the overdue line, tutorial.
- **Retail** (openrecet `probes/mod-loader-s18-adventurer-gear.md`, `-debt-and-trips.md`, `-shop-tables.md`): retail
  wears downgrades (one stat higher and sum·1.5 > old, or the upgrade box's hint with no test); every payment amount
  comes from `0x48d997` and the day summary that caches the night's amount runs OFF the engine thread (a Lua hook there
  never runs — found when the first debt test still paid 30,000: hence `debt.scale` as a native thunk); the tier 2 / 3
  window table's corner cell is unreachable (cell map, crafted tier-2 save, `tools/craft_tier.py`); Throw Away exists
  in retail, dungeon-only, and its drop queue would carry a house discard to the next floor (cleared by the loader).
- [L] API 1.17 (MOD-FORMAT rows, ENGINE-MAP "Adventurers' gear, debt, trips, discard, window table (S18)").
- [M] rebalance rows: No Downgrades (2.3, Rebalanced; better = a higher ATK+DEF+MAG+MDEF total, +N included: shelf
  picks skipped, sales not worn), Discard at Home (2.7, Rebalanced), Window Table Fix (2.8, Classic+; t5 → (10, 0),
  looked at against t3 one row down — that one ends behind the tall cabinet), Debt Size (3.1, Relaxed 75 % / Standard /
  Steep 150 %, fixed per game at New Game / NG+ / Survival; older saves Standard), Autosave (4.8, Rebalanced; File 100
  each morning, only over an empty file or an autosave; Continue unchanged), Short Expeditions (4.11, off), Tear's
  Extension (3.2, off: once a loop, weeks 1–4, ≥ 75 % in hand → the countdown takes it all, the rest × 1.25 is added to
  every amount until the next full payment; `debt.on_short` clears short / broke before the verdict), Fusion Uses
  (2.6: the box's second row lists the copies Yes takes, +N first — "Fusing Helm. Continue?" / "Uses Warrior's Helm,
  …" (retail's own first row kept: an unknown result stays hidden); Plain Copies takes the lowest +N copies, Rebalanced
  default Best = the game's choice), Completion Odds (4.10, off: the enemy's own unfound items ×2 / ×3 for its roll,
  taken from "nothing", never past 100 %; a chest keeps the game's tier and redraws within it with unfound items
  weighted ×N, from the CRT seed read but not advanced — the re-pick's odds checked (×3 ≈ 74 %), the hook live on no
  chest: no recording opens a tier-pick chest; dungeon1-charme's is d1 14F's fixed 3020 through the other spawn call), Bosses Drop More (4.6, off: one more of the boss's own items, 30 / 10 / 5
  proportions from retail's rand; dungeon2-25f-crown-kill: an extra Slime Liver at the kill), Quick Heal (4.9, off: Button 4 — unread by retail on a dungeon floor — eats the bag's
  food that best covers the missing HP, gated as the menu's Use), Dungeon Insurance (4.5, off: a fee by dungeon at the departure from the Adventurers'
  Guild; after a defeat's own pick the 3 most valuable other bag items are kept through retail's per-item path).
- **Found late: the call-site table was full.** `core/callsite.c` held 64 sites; with S18's hooks the rebalance mod
  needed 69, and the last ones (the dungeon draw pass, Skip Seen Scenes' fast_forward, one drop site) failed with only a
  log line — the build installed on cutestation at 07:55 had it. 256 now; `rebalance.lua` fails on "table full".
- Final gates (all rows in): rebalance 37 (no "table full"), text_events lecture 8 / loop 5, dungeon_hud 18, `det day2-shop
  --mods rebalance --end-at 4300` (sim / patch rows off) IDENTICAL.
- Gates: gear 4 (mirror = retail on 400 crafted sales; the mod never wears worse, refuses no upgrade, retail wore 37
  downgrades on the same states), debt_trips debt 9 (22,500 collected on payday-week2-paid) / trips 5 (0 → 0 → 1),
  discard 7, insurance 4 (dungeon1-run with a defeat forced on 1F: fee once, 3 Apples kept), quick_heal 5 (dungeon1-run: HP 5 → 22, the Apple gone), drops 4 (dungeon1-run ×3: 6 rolls, 4 raised), fusion 6 + 6 (best / plain: consumed = the plan, +2 vs +0 Slime Liver), window_table 5, autosave 8, debt_trips extension 6 (gameover-loop-dungeon0 with 25,000 before the
  week-2 night: forgiven, 6,250 carried, next amount 86,250, no game over), rebalance 36, world_deals 24, world_orders 14, ui 17, wide 6; `det
  market-buy-display` 640×480 vs 854×480 fill IDENTICAL; on_want refusing everything over shop-session-week3: only
  request customers, no errors; gear_log over 5 shop movies: 6 adventurer sales, mirror MATCH on each.
- Open: picking each copy by hand in the fusion box (the row is a policy), 4.4 (retry recipe in openrecet probes: snapshot at 0x436f97, reload 0x452f16), 4.7; the upgrade box (`0x46602e`) still offers a downgrade the mod
  will refuse to wear; the map's "2 periods" box is art (Short Expeditions: the 1.7 trip line says 1); autosave only in
  the morning (the town map is not a retail save point); Throw Away's "Use" buzzes at home as retail's does.

## S17 result (2026-11-29) — faces in the Notebook, the rest of Classic+, Rebalanced's friction rows

- **Retail** (openrecet `probes/mod-loader-s17-combo-and-late-orders.md`, `-dungeon-hud.md`, `-text-and-scenes.md`):
  the combo is zeroed by the opening, 8 / 40, pickup 17 and the master's state 11 (every tick of a visit without a
  paid deal); refusing a NEW order never touched it (S14 said otherwise); a seller can only be turned down by an offer
  they walk away from. A skipped order day comes back as queue kind 4 = a scolding visit (b5a8 5), no hand-over.
  The "30 % over base" lesson is shop dialogue (tuto1 record 97, also Tear's Selling Lecture), not an event script.
  Retail fast-forwards a seen script while Button 3 is held; loop count bank dword 0xb0f9. Drops = table
  `0x6956cb0`; projection `0x490c78` (out[2] is an INT); party billboards `0x4564d4`; Tear comes into dungeons.
- [L] API 1.16 (MOD-FORMAT rows, ENGINE-MAP "Portraits, combo, late orders, dungeon HUD, text, events (S17)").
- [M] rebalance: ledger + Orders page show the customer's standee (head and shoulders, LRU of 4); Honest Tutorial
  (tuto1 97–101 rewritten; tips for the first Just / Near / Combo / boom on a Tear card, kept in mod.store); Saying No
  Keeps Combo (lowball / no_stock / no_goods); Late Order Pickups; Skip Seen Scenes (loop ≥ 1, Button 4 = watch);
  Recette and Tear (Shown / Faded / Hidden); Drop Labels ("New!" = not in the book and not in the bag); Boss Health
  Bar (top middle). Combo and late pickups change the sim: on in Rebalanced, off in Classic+.
- Gates: combo_late — nothing / lowball / incomplete (kept at f5966 / f5036 / f7487), week3 (haggle f4162, over budget
  f6110, haggle f7321 not kept), late 9 (pickup machine, line 18, retail bytes back); text_events lecture 8, loop 5
  (2/6 on loop 2 in 43 ticks; retail with A ≈ 660); dungeon_hud 18 (drops, project, label "Bat Wing+2" + New!, companions hidden, Charme's bar after the intro); rebalance 36; `det day2-shop --mods rebalance --end-at 4300` with
  combo_keep / late_orders / skip_seen / honest_tutorial off IDENTICAL (with Honest Tutorial on, the only diffs are
  the lesson text it writes).
- Found on the way: an FFI call into retail from inside a callsite hook corrupted the Lua stack when retail's inner
  call went through another loader hook → `mem.project` is a C function; the API minor (`RML_API_MINOR`) has to move
  with `RML_API_VERSION` (a mod declaring 1.16 was refused).
- Open: a paid late pickup not seen (no recording has the goods with the due day skipped); line 18 for orderers other
  than Louie is code-only; the Faded mode's overlap box is a guess (owner's eyes); several bosses at once show one bar
  each (≤ 3); the tips card's place (left, y 300) not looked at in a live shop; mod.text inserts / event-script edits
  (the `0x46de89` hook) not built — the honest tutorial only needed record rewrites.

## S16 result (2026-11-28) — the rest of Classic+'s information rows (1.5, 1.9, 1.10)

- **Retail** (openrecet `probes/mod-loader-s16-classic-rest.md`): requests / order returns send the customer away when
  `(float)(budget·N)·1.2 < ask`, the budget taken after the third offer's −1 point (the tutorial skips only the
  request's check); gear stats = `0x48093f` (record stats, +N on the largest positive one), printed by retail only on
  Item Details (Button 3, `0x46a336`); item window `0x469b3a(x, y)` row layout; the Market / guild scene render is
  `0x494a73` (`0x493616` is only the fusion page); news ids 1..37 are the market news, bodies keep the `<` splice.
- [L] API 1.15: `customers.limit()`, `items.stats / stats_text / on_window`, `news.text` + `active()` text / rate /
  last_day, `on_draw(fn, "guild")` (MOD-FORMAT rows, ENGINE-MAP "Classic+ rest (S16)").
- [M] rebalance 0.3.0 (unreleased): Over-Budget Hint (Off / After a Miss / Always, default After a Miss; "More than
  they can pay" under the banner while the dial is over), News on the Map (bottom right of the town map, under the
  Market's options: "Longswords: price down (last day)", fads keep their sentence), Stats in the Item Box (retail's
  Item Details line under "Number possessed", moved left / shrunk before the "Button 3" hint). Looked at: dial, map,
  Market menu, item box at 640×480 (wine).
- 1.10 re-scoped: the design said "numbers on items"; retail already prints them on Item Details, so the row moves
  that line into the box everyone sees.
- Gates: classic_rest 14, world_deals 24 (limit ⇔ retail's over-budget on all 6 request decisions, incl. the third
  offer's lower budget), rebalance 32, store 35, rebalance_banner 5, world_time 12, world_orders 12, ui 17; `det
  day2-shop --end-at 4300` and `det market-buy-display --end-at 1640` `--mods rebalance` IDENTICAL.
- Open: the Merchants' Guild menu (more than 3 options) shows no news (no free rows); 1.4 tutorial lines need
  `mod.text`.

## S15 result (2026-11-28) — save protection (4.12)

- **Retail** (openrecet `probes/mod-loader-s15-save-pickers.md`): the pause Save page starts on header `0x56e578c` = the
  last slot loaded / saved (persisted in save.dat), so after New Game / New Game + / Survival it sits on another game's
  file (NG+ probe: 001, the source save); the ending's picker (`0x4808e2`) keeps the cursor it finds (001 in both
  ending probes); the "Overwriting file" box is the same for every occupied file. The S14 lead "the ending writes save
  slot 0" is the dead mode-3 staff roll (`0x41ee24`, quirk §170): nothing to fix there.
- [L] `mod.game.save` 1.14 (MOD-FORMAT row, ENGINE-MAP "Save pickers (S15)"): `run()` {id, start, slot, slots} — minted
  at New Game / NG+ / Survival, read back on Continue from the slot's mod.store file (which now always carries `run`);
  `slot_run / same_run`; `on_picker(fn(e))` → a slot; `on_overwrite(fn(e))` → {text, no} (the text pointer and cursor
  argument of `0x434def` swapped at the call). mod.store is now built at the first safepoint even with no mod
  (`lh_core_services`): before, a no-mod run built it late and missed the boot-time Continue.
- [M] rebalance row `save_protection` (Classic+ on): pause → this game's file, else the first empty one; ending → the
  first empty file (the pre-ending save stays); another game's file → "File 006 holds another game (Day 2).<BR>Overwrite
  it?" on No; this game's file → retail's box. Looked at: the box at 640×480 (wine).
- Gates: save.lua 20, save_ending.lua 7, rebalance.lua 32, store.lua 35; `det day2-shop --mods rebalance --end-at 4300`
  IDENTICAL. A movie that saves a new game replays differently with the row on (its presses start from another file):
  det those with `--modcfg rebalance.save_protection=false` (TESTING "Commands (S15)").
- Open: the box text is English-only (other editions: the hook checks the text starts with "Overwriting file", so it
  just stays retail's); a survival run's end-of-run save was not looked at.

## S14.6 (2026-11-28) — owner: "Louie due today" still not shown; the ledger's "Paid you … | …" line is ugly

- **Louie**: not reproduced. The play copy's save (slot 8, saved 01:19, Day 3) holds ONE order — Guildmaster, 2
  treasures, in 2 days — and retail's own Advance Order Summary on it shows that row only (looked at under wine).
  Whatever was on screen happened later in that session, unsaved. [M] the tracker now logs to rml.log every time its
  list changes (`[orders] day … | shown: … | slots: … | queue: …`): the next time it is wrong, `C:\rml-play\rml.log`
  says what the slots and the queue held.
- **Ledger**: `page.visible` (rows shown) + a row's `help` as a list of lines (core/lua/ui.lua). The Customers page
  shows 4 customers and, under them, the selected one's card, one fact per line: "Budget: 1,000 pix (50,000 at Lv
  10)" or "3 more points to Lv 1" / "Paid you: up to 132%, last 118% (4 deals)" / "Sold to you: from 55% (2 deals)".
- Gates: rebalance 25, ui 17, store 35, world_deals 21, world_orders 12.

## S14.5 (2026-11-28) — owner: the indicator shows an order 2 days out while one is due today; not in the corner

- **Cause**: opening the store clears the due slot and moves the order into the session's visit queue, so the
  indicator fell through to the next slot. `mod.game.orders.coming()` reads the queue's unserved pickups (probe on
  `order-return-sale`: the indicator's text now goes In 2 days → Tomorrow → Today → "Coming in today" at the opening
  f6454 → gone when the visit ends f8258). `customers.queue()` had `qty` / `days` swapped: fixed.
- **Corner + anchoring**: `mod.screen.anchor(side)` / `mod.ui.native.anchored(side, fn)` (core/wide.c `wide_force`): a
  mod's own quads take a HUD side. The indicator is a right-aligned list 6 px from the top-right corner at 640×480
  and 854×480 fill (looked at both): the two soonest orders by name ("Today: Woman", "Tomorrow: Man"), then a small
  "+1 more, Pause: Notebook". The Orders page lists queue pickups too ("Coming in today").
- Gates: world_orders 12, rebalance 25, wide 6; `det market-buy-display --end-at 1640` 640×480 vs 854×480 fill
  IDENTICAL; `det order-return-sale --mods rebalance --end-at 8400` (ledger + tracker off) IDENTICAL.

## S14.4 (2026-11-28) — owner: never saw an order reminder; wants a persistent indicator + a menu to check orders

- **Cause: the reminders were gone.** S14.1's rewrite of the deal line replaced the file from the deal block to the
  1.7 block and took the 1.8 block (morning + on-load reminders) with it; world_orders.lua was not re-run after it.
  Restored from 339ce37. Rule kept from this: after an edit that replaces a span of a mod's file, run every test of
  that mod, not the one for the row being changed.
- [M] **Order Tracker** (row `order_tracker`): the soonest active order stays on screen top right in the shop (free
  roam + store open; away during a customer and dialogue) and on the town map — "Order in 3 days: Louie, 2 scarves
  +1 more", pink the day before, orange on the day; a pause page "Orders" (name: quantity kind | when). With the
  ledger on too, the two pages share the pause entry, labelled "Notebook" (`ui.pause_label`). The map's separate
  due-order row is gone (the tracker is there).
- Gates: world_orders.lua 11, rebalance.lua 25, `det day2-shop --mods rebalance --end-at 4300` IDENTICAL. Looked at:
  the indicator in the shop, the Notebook entry, the Orders page (wine).

## S14.3 (2026-11-28) — owner: "More than they can pay" covers the item's picture; put it where the banner goes

- [M] every deal result (headline + chips) is drawn at the buying / selling banner's spot (304, 212 / 236): between
  the Base Price plate and the bubble, free while the customer answers; the rows leave the moment the dial (and the
  banner) comes back. `R.show_deal(e [, ticks])`. Looked at: over budget, near pin, a failed third offer.
  rebalance_banner 5, world_deals 21.

## S14.2 (2026-11-28) — owner: the trip line belongs top middle of the map, not on the bottom edge

- [M] the line is drawn one row per sentence from (344, 60), an order due today on the row under it (pink): the
  longest case ("A dungeon run from here takes 3 periods and ends the day" / "2 for the run, 1 for the stop you made" /
  the order) clears the clock + gold HUD at 640×480 and 854×480 fill (looked at both). world_time.lua 12.

## S14.1 (2026-11-28) — owner: " | " between the parts of the deal line doesn't look nice

- `mod.ui.native.toast` takes parts ({text, style}, …): several painted labels on one line, `gap` apart, each in its
  own style. The mod's deal result = a headline (Just price! gold 24 px / Near pin! / Deal / They haggle / No deal /
  More than they can pay) over a row of chips: Reputation pink (blue when lost), EXP yellow, Combo orange, notes grey.
  `R.deal_parts(e)`; `R.deal_line(e)` = the plain text ("Near pin!: Reputation +2, EXP +17, Combo x1").
- Gate: world_deals.lua 21. Looked at under wine (three cases); the Windows faces are the owner's look.

## S14 result (2026-11-28) — rebalance + QoL, core API round 2

Built (API 1.13; MOD-FORMAT rows, ENGINE-MAP "Deals, orders, time (S14)", openrecet
`probes/mod-loader-s14-deals-orders-time.md`):
- `mod.game.customers.on_deal(fn(e))` + `combo()`: one event per price decision in every machine with a dial (kinds
  0 / 1 / 2 / 4), built from the state before / after each sim call (no hook inside the machines): outcome, reputation
  points, grade, EXP rows, combo, gold. An accept fires when it is paid.
- `mod.game.orders`: the 10 slots, `list / due`, `on_morning` (a post on the countdown's one call site).
- `mod.game.time`: `period / owed / cursor / dest / cost(dest)`.
- `mod.ui.native.toast` (painted lines that fade; replace by id, stack) and `on_draw(fn, "map")` (the town map).
- [M] `mods/rebalance` 0.2.0 (not released): Deal History (ledger help line, `mod.store`), Deal Result Line, Trip Time
  on the Map, Order Reminders (morning + on load + on the map).

Retail facts found on the way (openrecet): the combo is a first-offer combo at any grade, ended by any answer but a
paid deal; a request over budget costs no reputation, an order pickup over budget −1; a town stop before the
Adventurers' Guild makes a dungeon run 3 periods (measured with the owed flag set by the test), the map's box says 2.

Gates: `world_deals.lua` 20, `world_orders.lua` 6, `world_time.lua` 12, `rebalance.lua` 23, `rebalance_banner.lua` 5,
`store.lua` 35, `ui.lua` 17; `det day2-shop --mods rebalance --end-at 4300` and `det town-rounds-week3 --mods rebalance
--end-at 4000` IDENTICAL; `det shop-session-week3 --mods rebalance --modcfg rebalance.ledger=off --end-at 8900`
IDENTICAL (12 deals, history written; with the ledger on the only difference is S13's pause list — the frame is
inside the pause menu — RNG equal).

Deviations / open:
- 4.12 save protection not built. Leads (code only, openrecet probe file "Leads"): the ending's "save clear data" Yes
  writes the working bank to SAVE SLOT `0x438b1e0` (= 0) whatever is there (`0x4905a8(v4)` in the credits function,
  all_ida.c:19095); the pause Save cursor starts on `0x56e578c` = the bank the run was loaded from (NG+ / Survival: the
  source save). Wants `mod.game.save` additions (current slot, first free, a cancellable save call) + `ending-week5-paid`.
- The deal rows' place (the banner's spot) and the map rows' (from y 60) were picked on wine shots; the Windows faces are wider.
- `on_deal` does not fire for the scripted tutorial machine `0x461c00` (its own states) or an order being placed (kind 3).
- The reminder toast on a loaded save goes up at the load call; it shows once the house draws.

## S13.3 (2026-11-27) — owner: the counter menu's plates move, then snap, in widescreen; label fill too fat

- Counter list (A at the counter): the plates slide in from x −246 at 30 px a tick (rows staggered by 16; the selected
  one ends at 10, the others at −30). The `counter` keys matched only at rest, so the list slid in centred and jumped
  to the left edge on arrival. `hud.txt` keyword **`keys`** (core/wide.c `slide`): a key that also matches on its way
  in from its side (same size, x beyond the rest x); the followers' rect reaches −400. Logged per frame on the owner's
  save: every plate L from the first frame.
- Labels: fill `fat` 3 → 1 (edge 2 kept), picked on cutestation beside `pause.tga`'s labels (`win_steam lbl`).
- Gates: wide.lua 6, `det market-buy-display --end-at 1640` 640×480 vs 854×480 fill IDENTICAL.

## S13.2 (2026-11-27) — owner: emote marks out of place in widescreen dialogue, a standee jumps when it crosses

- Reproduced on a copy of the owner's slot-0 save (counter → Open Store → script 5/7): `ase` (sweat, 0..128) and
  `hatena` ("?", 180..308) had no rule and stayed centred while Recette's standee (−102..410) went to the left edge;
  `giku` / `tameiki` anchored by their own centre. A standee crossing the screen switched L → C → R at 290 / 350.
- `core/wide.c` sides **P** (standees: shift ∝ the quad's centre, −1 at 154, 0 at 320, +1 at 486+) and **N** (emote
  marks: the shift of the nearest P quad this frame, else the previous one); `hud.txt`: `stand P`, `emote N` for ase /
  bikuri / giku / hatena / ikari / tameiki / zzz / kemuri / oya. Looked at: the three marks sit beside her head as at
  4:3; 5/7's crossing (centre 178 → 478) is continuous.
- "A charred lizard, a bat wing, and a slime liver? But we have those now! See?" — the same line break and the same
  touch of the bubble's edge in stock 4:3 (side by side): retail's layout, left alone.
- Label edges: width 2, near-black (pause entry `STYLE.menu*`, the mod's banner).
- Gates: rebalance 23, rebalance_banner 5, wide 6; `det day1-tutorial-to-day2 --end-at 3000 --cfg-a width=640
  height=480 --cfg-b width=854 height=480 aspect=fill` IDENTICAL.

## S13.1 (2026-11-27) — owner's first look: label style, banner on requests, a stray "8" on the price dial

- **Pause label**: plain glyph text stood out. `core/label.c` + `mod.ui.native.label / draw_label / STYLE`: the text is
  rendered once into a managed texture (GDI coverage at 3×, thickened, gradient, dark edge, shadow). Styles picked on
  cutestation against `pause.tga`'s own labels (`tests/mods/label_shots` via `tools/win_steam.py lbl --mods
  label_shots`): Comic Sans MS heavy, fat 3, white → periwinkle / yellow → orange when selected. Under wine the face
  falls back (looks fine, not the same).
- **Banner**: the mod only knew kinds 0 and 2. The dial is state 6 in every customer machine (probe: a request =
  kind 1 runs 1, 2, 3, 4, 5, 6, 15, 7, 10, 12 on `shop-session-week3` f3112–3841) → banner on kinds 0 (buying), 1 / 2 /
  4 / 5 (selling). Now "You are selling" / "You are buying" as a painted label at (304, 216): between the Base Price
  plate and the bubble. `tests/lua/rebalance_banner.lua`.
- **Stray "8"** (owner: on the dial at 108 %, every 8 pushed left): not reproduced under wine (same mods + settings,
  prices with 8s, replays at α 0.5). Probable cause, fixed: `core/assets.c` never forgot a freed texture's path, so a
  glyph texture created at a freed HUD texture's address (retail builds one texture per glyph, 200 cached) was taken
  for that HUD piece by the widescreen anchor table and pushed to the screen edge — one character, wherever it is
  drawn, until evicted. `assets_forget()` from the device's CreateTexture; rml.log says `[assets] address of freed …
  reused` when it happens (owner's log = the confirmation).

## S13 result (2026-11-27) — rebalance + QoL, core API round 1 (design: [M] `docs/mods/rebalance.md`)

Built (API 1.12; MOD-FORMAT rows, ENGINE-MAP "Pause menu entry, save hooks, roster slots", openrecet
`probes/mod-loader-s13-pause-entry-store.md`):
- `core/lua/config.lua` (was a C string in lua_host.c): `[presets]`, choice rows (a string with `values` / `labels`), `description` / `help`, `step`, `hidden`,
  `scope = "save"`, `preset_<id>`; `cfg.page{…}` generates the Options page (Preset row + a row per setting),
  `preset() / apply_preset() / on_change()`.
- `core/lua/store.lua`: `mod.store` — one text file per save slot beside save.dat (`rml_saves\slot_NN.txt`, bank
  checksum stamp, own data-only parser), hooked on retail's commit / load / bank backups / Clear Save Data call sites.
- `mod.ui.native`: `page("pause", …)` = pages under ONE extra pause-menu entry (type 7 before Exit Game; opens with
  retail's own slide), `page.width / on_open / hidden`, `on_draw(fn)` (house 2D pass).
- `mod.game.customers.slot / reputation / budget / roster` (closeness is indexed by roster slot, not customer id).
- [M] `mods/rebalance` 0.1.0 (not released: needs a loader release with API 1.12): "Rebalance + QoL" Options page
  (Preset: Rebalanced / Classic+ / Off), 1.1 customer ledger (pause menu → Customers; Reputation or Rep. + Budget),
  1.6 "YOU ARE BUYING / SELLING" over the price dial.

Gates: `tests/lua/store.lua` 35, `tests/lua/rebalance.lua` 23, `ui.lua` 17; `det title-options` / `pause-options-saved
--mods display,ui_demo` IDENTICAL; `det day2-shop --mods rebalance --end-at 4300` IDENTICAL.
A mod with a pause page differs from vanilla in exactly the pause list (`0x5cc678` pitch, `0x73e154c` count, two
entries of `0x74b2844`; RNG equal) on `pause-options-saved` — expected, the list has one more row.

Deviations / open:
- The pause entry's label is glyph text with a navy edge, not retail's painted label art.
- `scope = "save"` falls back to the global value while a save has none of its own (a mod that must freeze a value at
  New Game sets it then).
- New Game + / Survival start with the source save's store (the picker loads that bank first); a "new loop" signal is
  not built.
- The launcher shows a choice as its drop-down of raw `values` (no `labels`); `[presets]` are not shown there.

## S12.4 (2026-11-27) — owner: a tiny jitter in the idle bob (down → up) at 240 fps vsync off; smooth at 144 vsync

- `tests/mods/reshape_dump` on `dungeon0-wipe` f1365: an actor's sprite = 8 cells of 32 units (48 vertices, stride 24)
  in its LOCAL space, WORLD translation = the actor; an animation step swaps the set of cells (x 0..32 → 32..64 …).
  So S12.3's "new shape moved along the centroids' path" invented motion: the centroid moves when the set of
  non-empty cells changes (the bob adds / drops a row), the actor doesn't. A reshaped draw (`lerp & 4`) now uses frame
  k's vertices as they are; its transform still blends. `interp_scan`: f1365 / f1511 no longer differ from their
  neighbours at all (36 flagged frames left, all camera motion; was 38).
- `mod.gfx.interp_draws()` rows carry `stride`, `verts` (UP: up to 24 vertices, all floats), `world`.
- Gates: interp.lua 10, interp_late.lua 6, `det dungeon0-wipe --end-at 1600 --cfg-b fps=165 interp_census=1` IDENTICAL.
  Not checked at 240 Hz (no such display here): owner's eyes.

## S12.3 (2026-11-27) — owner: blast radius of leaving off-screen targets alone; Louie's sprite flickers at 144 Hz

- Off-screen users in retail (openrecet `widescreen-2d-and-projection.md` "Who renders off-screen"): two targets, three
  effects — pause / skip-prompt capture (2 frames), dungeon snapshot crossfade (1 capture frame, then 30 frames of
  that picture fading: replayed as usual), dungeon "wobble" afterimage (`0x4532bc(len)`: the LIVE scene off-screen
  every frame for 16–80 frames, laid over the uncleared picture). Nothing in the shop, town, events or menus besides
  the pause.
- Census (`tests/mods/rt_census`, lockstep): `bossrush-crystal-c` 79 wobbles = 2121 of 142.5k frames (1.5 %), 29
  crossfades; `crown-slime-wipe` 14 wobbles; `dungeon0-full` 0 wobbles, 1 crossfade; `day2-shop`,
  `town-rounds-week3`, `day1-tutorial-to-day2` none; `day-end-next-morning`, `ending-week5-paid` pauses only.
- Rule (replaces S12.2's "skip the off-screen draws"): a frame with an off-screen pass is presented once, as the game
  drew it, and never replayed (`Frame.offscreen`, `interp().offscreen_frames`). Cost: during a wobble (0.25–1.3 s)
  the picture runs at the game's 60 with the stock afterimage; one frame each at a pause / crossfade start. Before
  S12.2 those frames were interpolated but wrong (blur re-run per replay; afterimage blended once per replay).
  Pause picture fps=144 vs 60: diff 0.04. Not seen on the real GPU; no wobble scenario looked at by eye.
- Sprite tear (reproduced: `tests/mods/interp_scan` + `tools/interp_scan.py` on `dungeon0-wipe`, frames 1365 / 1511):
  an actor's sprite is several quads from its sheet; at an animation step the quads / their order change, and the
  per-vertex blend of UP positions mixed unrelated vertices (a garbage quadrant for the replays of that tick).
  `match_frames` now measures each matched UP draw: displacement uniform within 10 % of its size → per-vertex blend
  (a turning billboard), else `lerp & 4` = frame k's shape moved along the centroid's path. After: the same frames
  show a clean sprite at the mid position; `interp().reshaped` counts them (93 in 200 dungeon frames).
- Gates: interp.lua 10, interp_late.lua 6, `det market-buy-display` and `det dungeon0-wipe --end-at 1600` with
  `--cfg-b fps=165 interp_census=1` IDENTICAL. (Rate checks fail on a loaded box: run them alone.)

## S12.2 (2026-11-27) — owner: switch mods on / off without reinstalling; pause blur stronger at high fps

- Mod switch: rml_mods.cfg `rml.enabled.<id> = false` → the loader skips `mods\<id>` (Lua dir or `<id>.dll`), logs it.
  Launcher: a checkbox per row in Installed (saved at once; applies at the next launch). Checked under wine
  (`--modcfg rml.enabled.wardrobe=false`: "switched off", the others `mod ok`). Not looked at in the GUI yet.
- Pause blur: the pause menu's first frame runs two off-screen passes that feed each other (B ← texture A scaled
  down; A ← B × 12 zoomed quads at 8 % = the radial blur; then A over the picture at 26 %, fading in over ~20 frames).
  A replay re-ran the frame's calls, so A was blurred once more per replay. Replays now skip draws + Clears while an
  off-screen target is bound (`shim9_game_target()` = the picture; `interp_offscreen=1` / `interp_set{offscreen=true}` =
  old). wine 854×480 fps=144, shot 300 ticks into the pause vs fps=60: mean abs diff 0.06 (old behaviour 21.6;
  background strip 0.0 vs 39). Gates: interp.lua 10, interp_late.lua 6, `det … --cfg-b fps=165 interp_census=1` and
  `det pause-options-saved --mods display,ui_demo` IDENTICAL.
- Debug views: `mod.gfx.interp_passes()` (frame k's passes: rt, main, cleared, draws), `mod.gfx.interp_cmds()` (its
  target / clear / copy / texture / draw calls, 2D vertices as text).
- A first attempt (copies of the game target around replays of frames that don't Clear) was wrong: the feedback is in
  the two textures, not in the picture. Removed.
- Not pushed (pushes only when asked).

## S12.1 (2026-11-27) — owner: fps counter wrong; launcher into rml-play; push both repos public (MIT) with screenshots

- Overlay "present" line: the timers ran on x87, which D3D's Reset leaves at 24 bits (the S10.2 finding): QPC-ms
  doubles rounded to 16–32 ms after any live display change. `overlay.o` now builds with SSE2 math like `interp.o`;
  cutestation, before and after a Reset: present 6.944 ms at 144 Hz (`ui_perf.reset_at`). `mod.ui.stats().present_ms`.
- Mod windows auto-fit their content (a fixed first size left the dashboard one row tall).
- `tools/win_install.py` also installs `recettear-launcher.exe` + `rml_installed.json` into `C:\rml-play`.
- README pictures from the real game at 1920×1080 on cutestation: [L] `docs/img/overlay-144hz.jpg` (`ui_perf.shot`),
  [M] 12 pictures by `tools/showcase/shots/` (a scripted run: title, 4:3 / 16:9, free camera, first person, wardrobe,
  the three Options pages). `win_steam.py` finds that tool mod (`--mods …,shots`).
- Pushed: both repos public, MIT; [M] tags `<id>-<version>` for the 5 mods (the registry's raw URLs).

## S12 — launcher + release (2026-11-27; showcase runs in a parallel session, push still waits for the owner)

- [L] `launcher/` forked from sotes (`core/UPSTREAM.md`): `rml-core` (42 host tests) + `recettear-launcher.exe`.
  Proxy = `d3d8.dll` only; an older loader build is refreshed, a foreign `d3d8.dll` moves to `d3d8_chain.dll`.
  `loader.toml` = the loader's settings schema (15 keys; string settings with `values` = drop-downs). Its own
  devshell `.#launcher` (rust-overlay; the default shell is unchanged).
- [L] `tools/release.py` → `build/dist/recettear-mod-loader-0.1.0.zip` (8.5 MB: launcher, d3d8.dll, README.txt, LICENSES).
- [M] `tools/registry/registry.py` → `registry.json` from `mods/*/mod.toml` + `notes.json` (5 mods; URLs = raw files at
  the tag `<id>-<version>`, sha256-pinned; `--base` for a local server; `--check`).
- Gate, part 1 (`tools/win_launcher.py s12b`, clean copy `C:\rml-clean` on cutestation): the launcher fetched the
  registry, installed display / first-person / free-camera / unlock-menu / wardrobe (12 files, hashes verified),
  installed the proxy, launched; rml.log: 5 × `mod ok`, borderless 1920×1080 fill, 144 Hz recording; `save.dat` sha256
  unchanged; game dir = the vanilla files + d3d8.dll + mods\ + rml_*.
- All render-only mods at once: `rml det market-buy-display --end-at 1640 --mods display,free-camera,wardrobe,dashboard`
  IDENTICAL. With unlock-menu added (declared `render_only = false`): 12 dwords differ, all title-menu state
  (`0x9643358..`, `0x9643510`, `0x9643540`, `0x5d1bb4`), RNG equal.
- Open: the launcher's windows looked at by the owner (it has only run headless), vanilla save round trip from a
  modded save, tags + the first push (owner), README showcase ([M], parallel session).

## S11.1 (2026-11-27) — owner: the overlay drops the game below 60 fps (in game, not at the title)

- Cause: the overlay built its UI on every Present (144/s with high refresh) and every guarded read was a
  `VirtualQuery` (`bd()` = 2, `read_cstr` = 1 per character): the dashboard's shop view ≈ 135 ms a build on cutestation.
  Measured there (`win_steam.py uiperf-old --dll <8a39b08 build>`, borderless 144 Hz, shop): 7.4 presents/s, 9 ticks/s.
- Fix: `core/mem.c` answers reads / writes inside the exe's own sections from a table built at init (no syscall;
  `.data` holds almost every game global), `read_cstr` guards a run, not a character; `core/overlay.cpp` builds once
  per game frame (or after 100 ms without one) and redraws the same ImDrawData on the presents in between.
- After (`uiperf-new`, same settings): 144.0 presents/s, 60.0 ticks/s; build 0.16 ms × 60/s (mods' Lua 0.10), draw
  0.06 ms × 144/s. The loader window shows these numbers; `mod.ui.stats()`; `tests/mods/ui_perf` logs them.
  Owner: "perfect 144" (2026-11-27).
- Gates: world_static 26, dashboard 6, ui_imgui 14, hooks 11 (@fresh), `det market-buy-display --mods w_probe` IDENTICAL.

## S11 result (2026-11-27)

- [L] `core/lua/world.lua` (embedded beside game.lua, merged into the binding registry): `mod.game.items` (records,
  handles as retail prints them, find), `inventory` (storage, bag), `shop` (display grid, tables, tier, vending, today),
  `customers` (the one at the counter with the haggle numbers, records, closeness, queue, retail's grade),
  `dialog` (script, the line on screen, bubble, start), `audio` (BGM, `override` = a pre-hook on 0x499200: retail's
  selector re-asks every tick, so `play_bgm` alone lasts one tick), `guild`, `encyclopedia` (page + persistent seen
  flags), `news` (active, headlines, booms, trend), `calendar` (day, payments, EXP), `dungeon`, `actors`. API 1.11.
- [L] `mod.ui` — sotes' ImGui panel / window API on the dev overlay (engine thread, direct calls), `tree`, `table`.
- [L] `examples/dashboard` — the bindings live in one overlay window (day, payment, level + EXP bar, the customer +
  haggle, news, shelves, dungeon actors, dialogue, music).
- Gate: every binding has a test on a probe scenario (TESTING "Commands (S11)": 8 files incl. the dashboard, 78 checks, all pass);
  `rml det … --mods w_probe` IDENTICAL; hooks / gfx / ui / ui_imgui green. Untested acts: `dialog.start`,
  `audio.play_se / play_file / fade_out` ([port] signatures).
- RE (openrecet `probes/mod-loader-s11-bindings.md`): the encyclopedia flag is `+7 + subindex` (the doc said +8);
  dialogue row count `0x73a6bd0`; kind-0 customers share kind 2's state numbers; the BGM selector re-asks every tick;
  handle bit 4 = unappraised (from the port).
- Not done: speaker names as text (only the nameplate cell exists), a per-category market table (none in retail),
  the outstanding-orders table (port-only layout), the "dashboard" as a player-facing native page (it is a dev window).

## S10.2 (2026-11-27) — owner: "not perfectly smooth"; stock 60 option

**Owner check 2026-11-27: smooth** (cutestation, the S10.2 build) — S10 closed.

Measured on cutestation (exclusive 144, vsync) what the eye gets: the moment shown should advance by exactly one
refresh per present. Before: **sd 0.56 ms** (α sampled at submit time, which the tick's own work shifts 1–3 ms) and
~6 % of presents clamped at α 1 (the game records tick k 0.5–3.5 ms after its nominal time). Fixes:
- α sampled on the **vblank grid**: a phase locked onto the blocked Present returns (10 % of each error per return —
  DWM returns jitter); no vsync = the pump's cadence slot (a late pump skips whole slots).
- The shown moment = grid time − one tick − **4 ms margin** (`interp_margin`), kept inside a recorded pair by holding
  **k-2** as well: the replay picks k-1 → k or k-2 → k-1 (`replay_pair`; it ends by re-applying the recording's start
  state, so replaying an older frame leaves the device as the game left it). The late view gets u ∈ [−1, 1].
- A grid point *after* now was tried first: it overran the newest tick (α > 1 on a third of presents) — the last grid
  point at or before now it is.
- **The likely cause of the owner's jitter: x87 precision.** D3D's CreateDevice / Reset without FPU_PRESERVE leave the
  x87 at 24-bit precision (openrecet quirk §138); after any Reset (the display mod's boot-time apply = the owner's
  setup) interp.c's QPC-ms doubles (~1e8) rounded to 16–32 ms: every frame's timing was quantised. interp.c now
  builds with `-msse2 -mfpmath=sse` (SSE math ignores the x87 control word); measured again with the display mod's
  Reset in the path: sd 0.001 ms.
Result: shown-moment step **sd 0.001 ms exclusive, 0.020 ms borderless (vsync), 0.000 vsync off**; 0 holds; 144.0
presents/s, 60.0 ticks/s. Latency: one tick + 4 ms + ≤ one refresh (the price of exact steps).
- [M] display 0.3: Frame Rate "60 (stock)" = interpolation off; in Fullscreen it also sets the display to 60 Hz
  (retail's even pacing), other rates to the resolution's highest refresh (D3D's exclusive default is usually 60).
- `tools/win_steam.py --modcfg`; `interp_probe` logs the shown-moment step; `interp.lua` checks it (sd < 0.1 ms).

## S10.1 (2026-11-27) — mouse look at the display rate (owner: yes to that, no to prediction)

Interpolation keeps the picture one tick behind; for first person the turn is what you feel, so the view is now sampled
per refresh. The camera binding records each frame's pose (eye / target / yaw) of a mode with `late(p)`; per replay
it calls `late` with the pose lerped at α, the mode re-aims from `mod.input.mouse_pending()` (motion since the tick's
latch: yaw_tick + dx·sens, pitch likewise — continuous across the latch), and the loader builds the view with retail's
own D3DX calls (LookAtRH × RotZ(`0x6051c4`/2) on its own buffers) and puts it on every draw whose VIEW was the house
view `0x73de29c`. Eye position stays interpolated; billboards keep the tick's facing basis (sub-tick rotation: not
visible). Pad turning (Skill 1/2) still steps per tick. API 1.10 (also fixes `RML_API_MINOR`, left at 8 by S10).

Gates: `tests/lua/interp_late.lua` 6/6 (late at offset 0 = retail's frame bytes; offset turns the picture; once per
refresh), FP's own late vs its tick pose at α 1: 150 px differ by float rounding (3 > 8/255); cutestation, exclusive
144 Hz, first person on: late view 144/s, 144.0 presents/s, 60.0 ticks/s, interval sd 0.47 ms; regressions
`first_person.lua` 26/26, `fp_display.lua` 9/9, `camera.lua` 20/20. Owner feel check: mouse look in first person at
144 Hz.

## S10 result (2026-11-27)

Gate (owner's monitor is a 144 Hz panel, desktop at 60 → measured at **144**, not 165): cutestation RTX 5060, Steam exe,
exclusive 1920×1080 @144, vsync on, `fps=auto`, walking the shop (`tests/mods/interp_probe`): **144.0 presents/s at
60.0 ticks/s** (no speed change), present interval 6.94 ms sd 0.5 max 8.4, replay 0.1 ms CPU, α never steps back, 0
lock conflicts. `rml det market-buy-display --cfg-b fps=165 interp_census=1` IDENTICAL; census on/off shots
byte-identical; `tests/lua/interp.lua` 10/10 (wine, free play: 144 presents/s, 60 ticks/s, replay at α 1 = retail's
frame byte for byte, fps live, device reset); regressions `gfx.lua` 14/14 (with interpolation on), `hooks.lua` 11/11,
`wide.lua` 6/6. Owner feel check pending (smoothness / latency). Sheets: `/mnt/ephemeral/recettear-mod-loader/s10-sheets/`
(real k-1 · α 0 · α 0.5 · real k).

Built:
- **Deviation from the plan (engine snapshot → D3D replay).** Retail's render `0x4547ab` mutates state (ESC-prompt
  phase `0x6a4999c`, counters, glyph cache), so "render at α, restore" would need savestates of game memory around
  every extra render. Instead `core/interp.c` records the D3D9 stream of each real frame (generated thunks in
  `obj/d3d9_fwd.h` → `irec_call`: args, UP data, COM refs, a device-state shadow → each frame's start state), matches
  frame k's draws to k-1's (signature + nearest anchor; camera cuts / jumps > `interp_maxd` snap) and replays k at α:
  WORLD / VIEW / PROJECTION and DrawPrimitiveUP world positions lerped; 2D (XYZRHW), unmatched draws and animation
  frames (UVs) as k. One tick of latency. Covers every scene at once (shop, customers, dungeon, particles, cameras of
  the camera mods) and is render-only by construction.
- Pacing: clock call site (pre) + the tick's Sleep `0x47bfa7` redirected; α from retail's nominal tick time
  (`0x73de61c` − `0x73de624`/3). Shim: `present_out` factored out, `shim9_present_now`; Reset drops held frames first.
- d3d8to9 patch: `rml_res_lock` on Lock / LockRect (a held resource rewritten = that frame shown as is) — never seen.
- API 1.9: `mod.gfx.interp / interp_set / interp_replay / interp_draws / interp_trace`; cfg `fps = 60|auto|N`,
  `interp_census`, `interp_maxd`, `interp_2d`. [M] display 0.2: Frame Rate row live (60 · Auto · 120 · 144 · 165 · 240,
  default Auto = retail on a 60 Hz display), saved as `display.fps`.
- Tests: `tests/lua/interp.lua`, `tests/mods/interp_shots` (quality pictures), `tests/mods/interp_probe` (numbers in
  rml.log for Windows runs, optional `seq.txt` taps).
- RE: openrecet `winmain-and-bootstrap.md` "Presentation between ticks".

Deviations / not done:
- **Latency**: the picture is one tick behind (standard for interpolation); 60 stays the lowest-latency choice.
- First person mouse look → done in S10.1 (late view).
- `mod.on_present` stays per game frame (Lua at every replay would cost).
- Lerped: positions / matrices only; 2D slides (menus) snap unless `interp_2d=1` (experimental, not looked at).
- Pre-existing, not S10: black rectangles at the shop's corners at 854×480 `aspect=fill` (there with interpolation off
  too; likely the diorama's edges beyond the 4:3 view, cf. Risks "missing sides") — widescreen follow-up.

## S8 result (2026-11-27)

Gate: contact sheet of every Recette picture × Original + Midnight / Sakura / Forest
(`/mnt/ephemeral/recettear-mod-loader/s8-sheets/contact.png`, 13 pictures) + in-game scenes (`scenes.png`: shop sprite,
the Wardrobe page with its live preview, event standees, the pause art) — owner eyes pending. `tests/lua/wardrobe.lua`
16/16 (page, presets recolour the resident field sheet, region edit → Custom, Button 3 hue, Reset All → **texture hash =
vanilla's** `876e9c9d`, **survives a device reset**); **restart**: `--keep-modcfg` → Forest hash identical; `rml det
market-buy-display --mods wardrobe --modcfg wardrobe.preset=Midnight` IDENTICAL; regressions `ui.lua` 17/17, `hooks.lua`
11/11, `wide.lua` 5/5, `gfx.lua` 14/14 ✅.

Built:
- **Asset layer (API 1.8)**: `core/imgfile.c` (TGA / BMP ⇄ RGBA), `core/recolor.c` (region recolour: rules = LAB seeds +
  per-image `only` / `not` / `none` rects + `drop`; segmentation + LAB recolour keeping shading, memoised per colour),
  D3DX hook `0x4cd30e` with the path from `0x47193c` in TLS → transform in C on the loading thread; `mod.assets.recolor /
  recolor_set / reload(glob) / hash / stats`; reload = retail's own free `0x4718d2` + loader on the same slot.
  `tools/librecolor` = the same C as a host .so for authoring. UI kit: row `swatch()` / `alt()` (Button 3), `page.draw`.
- [M] **wardrobe 0.1.0**: `regions.txt` (10 regions + hidden keep_gold / keep_line; standee / chibi / pause rects; the
  field sheet's palette named colour by colour), `palettes.txt` (3 presets), a "Wardrobe" page in the title + pause
  Options (Preset, 10 regions with swatches, curated palette ← →, Button 3 palette → hue → light → sat, Reset All), live
  preview = her field sprite front + back left of the panel, debounced reload (≈ 30 ms per change under wine).
  [M] `tools/wardrobe/wardrobe.py overlay | sheet | lab` (authoring on the user's own extracted files).
- Tools: `rml up --keep-modcfg` really keeps `rml_mods.cfg` (the run dir was rebuilt first); `tests/mods/wr_shots`.
- RE: openrecet `docs/findings/texture-loader.md` "Slot table, free + reload; Recette's pictures".

Deviations:
- **Options page, not a pause-menu entry** (pause-menu entries still unbuilt) — reachable from the title too.
- **No first-run masks / consent prompt**: masks are computed in memory at every load from the rules (nothing derived
  touches the disk), so there's nothing to generate up front.
- `mod.assets.transform(fn)` in Lua isn't offered: loads run on worker threads; transforms are C (recolour sets) only.
- Not covered: `bg_recettear.bmp` (painted town behind her), ending screenshots, HUD face icons.
- Live preview = the field sprite only (standees aren't resident outside events).

## S7.1 (2026-11-27) — owner feedback on the S7 build

- **W opened the pause menu** on Windows: retail reads W through DirectInput (its default binding = button E = pause)
  on the same poll the loader filters, and the mod's per-tick `consume()` landed one poll late. Wine's headless DInput
  sees no keyboard, so the S7 test never had the bit. Fix: `mod.input.block(vk, on)` (API 1.7) cuts the bits retail's
  own bindings give a held key at the poll itself (key state from the WndProc + GetAsyncKeyState while focused);
  first-person blocks W A S D while it is the mode. `first_person.lua` now ORs retail's W binding in at the poll (a
  DirectInput stand-in) and checks W pauses without first person and doesn't with it (26/26).
- **The counter's choice list at 16:9** (Open Store … Cancel): the Cancel plate fell inside the merchant-level rule and
  went to the left edge alone. New HUD group `counter` (keys: the 256×64 item_win plates at x −30 / 10) anchors every
  plate + its text left; HUD table keyword `abs` (a follower rect not shifted by the key's y — groups keyed by a list).
- Owner follow-up: on a merchant level 99 save the list has 7 rows (+ Change Tables) from y 128, above the group's
  follower rect (y ≥ 170): "Open Store"'s text stayed centred. Rect from y 60 (checked on the owner's own save).
- Gates: `first_person.lua` 26/26, `fp_display.lua` 9/9, `wide.lua` 5/5, `gfx.lua` 14/14, `hooks.lua` 11/11, `rml det
  market-buy-display` 640×480 vs 854×480 fill IDENTICAL.

## S7 result (2026-11-27)

Gate: `tests/lua/first_person.lua` 25/25 (cycle 0 → 2 → free → first person → 0 with the dword 0 / 2; eye = Recette's
position + 2.6; own billboard + shadow hidden; m00 = 1/tan 50° (100° horizontal) and zn 0.1 in retail's projection;
yaw snapped; view = yaw + pitch; standing still faces the view; **left click talks to Tear**, her menu releases the
mouse, right click backs out; W walks along the view (dot ≥ 0.95) and never opens retail's W = pause; Tab = pause,
right click closes it; leave restores retail's projection + billboard; **walking into the door shows retail's "go!"
tooltip, left click leaves the shop**) at 854×480 fill and at 640×480 ✅; `tests/lua/fp_display.lua` 9/9 (**left click at
a table opens retail's display menu**, mouse released + right click backs out; **left click at the counter opens the
counter menu** (cc08 10)) ✅; regressions `camera.lua` 20/20, `ui.lua` 17/17, `hooks.lua` 11/11, `gfx.lua` 14/14,
`wide.lua` 5/5; `rml det market-buy-display --base cam_det --mods cam_det,free-camera[,first-person]` IDENTICAL (free
unrotated still render-only after the on_tick reorder; first-person loaded alongside changes nothing), `rml det market-buy-display`
640×480 vs 854×480 fill and `rml det title-options --mods display,ui_demo` IDENTICAL ✅. Looked at
(wine 854×480): the shop from Recette's eyes, Tear, tables, the door, the display menu over the view, the Options page
(`/mnt/ephemeral/recettear-mod-loader/s7-sheets/`). Owner feel check on cutestation pending.

Built:
- **Loader API 1.6**: `mod.game.camera.set_projection{hfov | fov, near}` (rewrites fovy / zn of every house 3D
  projection into `0x73de2dc` with zn 1.0, armed from the pose post to the 3D pass return `0x45bc77`; horizontal FOV
  at the real aspect), `set_yaw_offset(r, snap)` (snap = the yaw itself too: no 0.0628 rad/tick step), `add_mode{order}`
  (cycle position; folder order would put first-person before free), a mode's `on_tick` now runs before the yaw update
  (an offset set there applies the same tick); **`mod.game.party`** (`pos(slot)`, `facing / set_facing`, `octant`,
  `sprite_top`, `hide_self(on)`: leaf skip at `0x4564d4` + shadow quad collapse after `0x45ae17`, render only);
  `mod.game.scene.submenu()` (cc04) / `free_roam()` (cc08 1 / 4, no display menu / dialog / cinematic).
- [M] **first-person 0.1**: eye at the head (`eye_height` 2.6; sprite top 3.42), mouse look via raw input while the
  window has the focus (released in menus, pause, cinematics, on alt-tab), pitch ±1.25; W A S D → pad Up / Left / Down
  / Right everywhere in the house + pause (retail's own bindings of those keys swallowed: W = button E = pause); left
  click = A; right click = menu (button E) in free roam, Button 2 in menus; Tab = menu; Backspace levels the view; pad
  Skill 1/2 turn, 3/4 look, 5 level; standing still, Recette faces the view (so A reaches what you look at); her
  billboard + shadow hidden; FOV 100° horizontal (70–130), near 0.1 (0.3 without D24); ease-in from retail's pose
  (~12 frames); outlined reticle + help box in free roam only; a "First Person" page in the title + pause Options (FOV,
  sensitivity, invert Y, eye height, help) — live.
- Tools: `rml up --cut F` (a movie's input only up to F — `--end-at` doesn't stop the replay); `cam_det.mode`
  (`--modcfg cam_det.mode=first_person`). RE: openrecet `docs/findings/house-camera-and-modes.md` "Party, interaction,
  first person".

Deviations / moved:
- **Not render-only** (by design): the yaw is retail's own (walking follows the view) and standing still writes the
  facing — a replayed movie diverges once FP is on (day2-shop: its A presses talk to Tear instead).
- **Customers**: served in retail's own cinematic (stage class 1 from the shop opening) — FP hands the camera back
  there and comes back after, so there is nothing to click in first person; checked with day2-shop.
- No pad right-stick look: retail reads only lX / lY and the loader exposes no stick axes (Skill buttons instead).
- The dioramas' open sides show the void (known look); Tear and customers are billboards that face the eye, large
  when close. The eye can sit inside a wall when Recette presses against it (near 0.1).
- Mouse look is not recorded in movies (mouse input isn't, S2 note).

## S6 result (2026-11-27)

Gate: `rml det market-buy-display --base cam_det --mods cam_det,free-camera --end-at 1640 --also-dump 900` IDENTICAL
(free entered at f798-ish, unrotated, help box drawn) ✅; `rml det day2-shop … --end-at 4300` IDENTICAL with free active
through customers, the counter cinematic (stage class 1 f964–f3652: hands back, free again after) ✅; `tests/lua/camera.lua`
16/16 (cycle 0 → 2 → free → 0, dword only 0 / 2, untouched free == retail pose bit for bit, turn via the yaw target + yaw
follows + target kept, zoom 30 / height 20 exact, reset, retail's yaw target back on leave, `set_mode`) ✅; `ui.lua` 17/17,
`hooks.lua` 11/11, `gfx.lua` 14/14, `wide.lua` 5/5 ✅. Looked at (wine): the shop at 0 / 90 / 180 / 270° + zoomed out,
help box (`/mnt/ephemeral/recettear-mod-loader/s6-sheets/`). Owner feel check on cutestation pending.

Built:
- **`mod.game.camera`** (core/lua/game.lua, API 1.5): getters; `add_mode{…}` = mod modes after retail's 2 in the Button-4
  cycle (the press is taken at retail's cycle point `0x486c66`; the dword stays 2); a mode's `pose(p)` edits retail's
  pose output after `0x45bc0b` (retail's pose + its rand() shake untouched) and the view is rebuilt with `0x40120c` before
  the billboard basis; `set_yaw_offset` steers retail's yaw target (walking stays camera-relative like retail's cinematic
  turns; retail's value back on leave and while a cinematic owns it); `draw()` after the house 2D pass `0x40c962`; the
  last mode in `rml_mods.cfg` (`rml.camera_mode`), re-entered at the first house tick when the save's dword is 2.
  Builders now get (mem, sym, hook, log, cfg_get, cfg_set).
- [M] **free-camera 0.1**: `[ ]` / right-drag turn, PgUp / PgDn / wheel zoom (6–40), Home / End height (2–40), Backspace
  reset, pad Skill 1–4 turn / zoom, Skill 5 reset (consumed while active); eased; view saved in `rml_mods.cfg`; help box
  for ~5 s on entry.
- `mod.ui.native.panel` falls back to a drawn box where `dungeonbord.tga` isn't loaded (the shop).
- `rml up` starts `rml_mods.cfg` from `--modcfg` only (`--keep-modcfg` keeps it); `rml det --modcfg`; `tests/mods/cam_det`
  (Button 4 + `set_mode("free")` on both sides + a transition log); det mask: retail's glyph cache + debug text screen
  (`tests/lockstep/env-draw.txt`). RE: openrecet `docs/findings/house-camera-and-modes.md`.

Deviations / moved:
- **Turning changes the sim** (by design: retail's yaw target, so walking follows the view) — render-only holds unrotated;
  a rotated free camera is a different walk, as retail's own camera turns are.
- No per-room clamps beyond distance 6–40 / height 2–40: off the ¾ angle the dioramas show the void (known look).
- Dungeon / town: no Button-4 cycle there (house only); `C.house()` = game scene + stage view type 0..4.
- Restore of the saved mode is logic-checked only (no save with the dword at 2 among the probe saves yet).
- FOV / near override → S7 (first person).

## S1 result (2026-11-26)

Gate: hello logs + title screenshot on the unpacked exe under wine ✅; native `RmlModInit` example + Tier-1 hook
add/remove ✅; a mod erroring at init / in on_frame is logged + isolated, the game runs on ✅; vanilla vs
proxy-without-mods reach the same title (visual; exact state identity = S2 `rml det`) ✅. **Steam exe**: under
wine attach only (SteamStub needs a Steam client); on cutestation via Steam: full bring-up + hello + shot ✅
(HANDOFF "Steam exe on cutestation"). Deviation: `on_frame` hooks render `0x4547ab`,
not the loop tick (busy-spins ~40k calls/s — ENGINE-MAP). Not done (moved): the ImGui snapshot pipeline
(`ui.cpp`) → S3 with the DX9 backend; flake carries no ImGui build yet.

## S4 result (2026-11-26)

Gate: 23 scenes (title, load, options, shop, haggle, Tear's lecture + haggle tutorial, town map, events, guild hire,
dungeon title / HUD / failure, pause item + equip, encyclopedia) at 4:3 / 16:9 / 21:9 under wine — sheets in
`/mnt/ephemeral/recettear-mod-loader/s4-sheets/` (owner eyes pending); looked at by the agent: nothing clipped or
misplaced that retail shows at 4:3, HUD widgets at the screen edges, pictures pillarboxed black, fades / scene RT /
blurred pause background full width ✅. `rml det market-buy-display --cfg-a 640x480 --cfg-b 854x480 aspect=fill`
IDENTICAL (RNG `754817b6`) once the projection x-scale dwords are masked (`tests/lockstep/env-size.txt`) ✅;
`rml det dungeon0-wipe --end-at 2400` (combat: damage markers through `0x490d29`) IDENTICAL too (RNG `e7d3847d`;
only heap texture pointers differ) ✅. `tests/lua/wide.lua` 6/6, `gfx.lua` 14/14, `hooks.lua` 11/11 at 16:9 ✅.

Built: `core/wide.c` (call-site hooks on the 18 PerspectiveFovRH sites + the marker projection `0x490d29`; the scene
RT texture at the real size; XYZRHW `DrawPrimitiveUP` remap on a copy: stretch fills, pillarbox pictures (margins
cleared black unless something was already drawn there), centre + clip to the 4:3 column, HUD anchors), the HUD table
`profiles/en-1.108/hud.txt` (key atlas quads + same-atlas followers, slide offsets followed), `core/assets.c` (asset
layer seed: the UI loader `0x47193c` → texture → path, any thread), cfg `aspect / hud / fullbg / clip2d`, API 1.3
(`mod.screen.draws / reload_hud`, `info.view_w / aspect / wide`), `tests/mods/wide_inv`, `tools/sheet.py`. RE:
openrecet `docs/findings/widescreen-2d-and-projection.md`.

Design choice: retail keeps seeing a **4:3 back buffer** (`0x5cbc04` = view_w) — all its layout / RT / 2D math is
untouched; only the real target is wider. Every 2D draw is one FVF (`0x1c4` DPUP), so one remap point covers it all
(no per-site patches of the ~430 virtual-space literals).

Deviations / moved:
- **HUD anchoring is table-driven** (no heuristic): widgets seen in the S4 scenarios only (shop money / level, dungeon
  party / floor / marker, button hints). Unlisted widgets stay centred (correct, just not at the edge) — extend the
  table as scenes turn up (`mod.screen.draws(nil, true)`).
- **Off-screen layout is clipped** to the 4:3 column (load-game neighbours, slide-ins, standees cut where retail cuts
  them); `clip2d=0` shows it. Non-quad 2D (EXP gauge fans) is not clipped.
- **Event / menu backdrops stay 4:3** (pillarbox); `fullbg=stretch` stretches them. The 3D behind them shows the
  diorama void at the sides (as S0 expected).
- `backend=d3d8` gets the same remap (it lives in the D3D8 wrapper) but no letterbox around it.
- Live aspect change → S5 (display mod; the remap reads `g_gfx` at bring-up).
- Owner feel check on cutestation still due (S3's + widescreen): one command in HANDOFF.

## S5 result (2026-11-26)

Gate: `tests/lua/ui.lua` 15/15 (pad-only: Options from the title, header row, page switch, choice / button rows, scroll,
Button 2 out of a mod page, reopen on retail's page, live aspect 4:3 ↔ fill through retail's Reset, hud / fullbg live) ✅;
`gfx.lua` 14/14, `wide.lua` 5/5, `hooks.lua` 11/11 at 16:9 ✅; `rml det` with `--mods display,ui_demo`:
market-buy-display (f1640), title-options (f1800), pause-options-saved (all five retail settings changed + the dirty-exit
save, our header drawn over the pause panel) IDENTICAL ✅; `rml det market-buy-display` 640×480 vs 854×480 fill
IDENTICAL with the always-installed wide hooks ✅. Looked at (wine): the Display page on the title and pause, 4:3 and
16:9 (`/mnt/ephemeral/recettear-mod-loader/s5-sheets/s5-display.png`); live: 640×480 → 854×480 fill → 2× → 800×600 4:3,
windowed → exclusive 2560×1600 → borderless, saved settings applied at start. Owner eyes + cutestation feel check pending.

Built:
- **Live graphics** (`mod.gfx.apply / modes / monitor / wanted`): the request is stored and the device made lost; retail's
  own lost-device path frees its RTs and Resets, and the D3D8 Reset wrapper applies it first (geometry, window style,
  `0x5cbc04/08`, `wide_configure`); retail's reload recreates its RTs at the new size. fullbg / hud apply without a Reset.
  The widescreen call-site hooks are now always installed (no-op at 4:3).
- **`mod.ui.native`** (`core/lua/ui.lua`, one shared instance): pages on the title + pause Options (shared panel render
  `0x49c050`); a header row (item_win arrow plate, 3-sliced) reached with Up from the first row, Left / Right switch pages;
  6 visible rows of 40 px on retail's dungeonbord panel, values right-aligned + shrunk to fit, green arrows on the selected
  value, scroll arrows, a help line; retail's hand (`0x435710`) and SEs. On a mod page the host logic sees only Button 2.
  Widgets: `text / measure / quad / fill / art / panel / plate / help_box / swatch / se`; rows: `choice`, `button`, raw.
  RE: openrecet `docs/findings/options-page-hosts.md`.
- `mod.assets.slot/path`, `mod.game.options`, API 1.4; `rml up --modcfg`; det masks retail's 2D quad array when the
  sides' mods differ (`tests/lockstep/env-draw.txt`).
- [M] **display 0.1**: Display Mode / Resolution / Render Scale staged (`*`) + Button 1 = one Reset; Aspect / Backgrounds /
  HUD Anchor / VSYNC live; saved in `rml_mods.cfg` (`display.*`), applied at start.

Deviations / moved:
- **Pause-menu entries** (new rows in the pause list) not built → S8 (the wardrobe is their first user).
- `mod.game.draw2d / font` are `mod.ui.native.quad / text / …` (one drawing module).
- Display rows **Frame Rate** (S10), **HD Textures** (S9), **Sprite Filter** (not built) are greyed placeholders;
  render scale 1.5× not offered (the loader's scale is an integer).
- Saved settings reach the loader at mod init = **one Reset right after boot** (a flash); reading `display.*` before
  CreateDevice is the fix if it bothers. No "keep these settings?" revert timer for resolution / fullscreen yet.
- The reference screenshot isn't in the repo: the page follows retail's own Options panel (rows, colours, hand, pitch).
- The header row changes what Up on the first row does (retail wraps to the bottom) — menu-only; the det runs above
  don't step onto it.

## S4.5 result (2026-11-26) — S4.4 regression: the menu hand under cover

- The pointing hand (`nowloading.tga`) is every menu's cursor, and the guild / depart / dungeon-select screens also
  zoom a picture under `fullbg=cover` (`boukenguild_bg.bmp`), so S4.4's `Z` rule moved the hand off its lists there
  (adventurer selection, depart items, item list, dungeon select). Fix: `Z` rules take `on:PATTERN` (only when the
  zoomed picture is that texture); the world-map rules say `on:bmp/worldmap_*`. Looked at: dungeon2-run f14400–16500
  (world map, adventurer selection, depart + item lists, dungeon select) under cover — hand on its row everywhere.
- Gates: `wide.lua` 6/6, `rml det market-buy-display` 640×480 vs 854×480 fill + cover IDENTICAL.

## Widescreen backlog (owner ideas, not scheduled)
- Depart screen (guild: the "Depart!" slot list + the item list) could use the wide screen: retail slides / overlaps
  the two panels inside the 4:3 column — spread them apart instead (owner 2026-11-26).
- "LEVEL-UP!" banner under the chain counter: not seen at 16:9 yet; likely belongs to the chain group.

## S4.4 result (2026-11-26) — world map, pickup notice, shake

- **World map** (`0x49e3a3`): the "If you return now no time will pass" / "Going to a dungeon…" bubble (item_win
  (28,80)–(148,160), points at the day dial) joins the money group (L). Under `fullbg=cover` the place buttons
  (`mappoint.tga`) and the hand (`nowloading.tga`) follow the zoomed map (new table action **Z**: centre mapped like
  the picture's pixels, size kept, clamped onto the screen — "Recettear" at 16:9 and also Adventurer's Guild at 21:9
  get clamped); without a zoomed picture Z = centre.
- **Item pickup notice** (dungeon, item_win plate 168×21.6 at (420,93) + item icon + text) → R group; new texture token
  `@glyph` (generated text textures only), so combat numbers drawn there stay put.
- **Screen shake fix**: full-width detection allows ±6 virtual px — the shaken scene RT (−2..638) was centred, not
  stretched, so the margins flashed during shakes.
- Looked at (dungeon2-run f12600 / 14400 / 19600; 854 auto, 854 cover, 1120 cover). Gates: `wide.lua` 6/6,
  `gfx.lua` 14/14, `hooks.lua` 11/11, `rml det market-buy-display` 640×480 vs 854×480 fill + cover IDENTICAL.

## S4.3 result (2026-11-26) — owner feedback on S4.2

- **Enemy HP** (dungeon, top-right `ene_hp2.tga` plate, slides in from above) → R group: the plate keys it; bar
  pieces, the enemy's `bmp/en/*_mini.tga` icon, "Lv" and the HP digits (`hpmp_base`) follow. dungeon2-run f17000–19600.
- **Chain counter** ("N Chain!", `0x407cac`, shown while `0x438b90c > 0`: digits from x 16 + label (96,160)–(192,200)
  of `item_win.tga`) → L group; new key keyword `keyy` (y must match too: 96×40 item_win pieces exist in menus).
  Checked by setting `0x438b90c` in a dungeon0-wipe run.
- **fullbg=cover exceptions**: the table's per-picture choices now apply under cover too, and a `C` rule keeps a
  picture as is — fixes the title frame (`title_waku`, X) being zoomed to its side edges, and keeps the pause art
  (`pause_bg_rete.tga`: Recette + Tear) unzoomed. More exceptions = one `C` line in `hud.txt` each.
- Not seen yet: the "LEVEL-UP!" banner under the chain counter (no recording reaches it at 16:9 yet) — likely needs
  the chain group too.
- Gates: `wide.lua` 6/6, `gfx.lua` 14/14 (cover), `hooks.lua` 11/11, `rml det market-buy-display` 640×480 vs
  854×480 fill + cover IDENTICAL (RNG `754817b6`).

## S4.2 result (2026-11-26) — interim pictures until S9 (owner: AI upscale + extension built last)

- `fullbg = auto | pillar | cover | stretch` (core/gfx.h): **auto** (default) = the HUD table's per-picture choice,
  else pillarbox; **pillar** = every picture pillarboxed (table ignored); **cover** = every full-screen picture zoomed
  to the full width, rows cropped evenly (no distortion); **stretch** = every picture stretched. The display mod (S5)
  exposes it as a widescreen mode.
- Table action **X** (extend): a frame / border quad → three quads (left half at native scale on the left edge,
  right half on the right, the source's centre column stretched between) — `title_waku.tga` now keeps its rounded
  corners at the screen corners. The D3D8 wrapper draws the rebuilt buffer (`wide_out_prims`).
- Looked at (wine, 854 / 1120 × 480): title (cover backdrop + extended frame), town-rounds-week3 event `bg_hiro1.bmp`
  auto (pillarbox) vs cover, guild backdrop cover. Gates: `wide.lua` 6/6, `gfx.lua` 14/14 (fullbg=cover), `hooks.lua`
  11/11, `rml det market-buy-display` 640×480 vs 854×480 fill + cover IDENTICAL (RNG `754817b6`).

## S4.1 result (2026-11-26) — owner feedback on the S4 build

Owner tried the shortcut with `aspect=fill`: fill + UI layouts mostly fine. Fixed / added:
- **Minimap split** (half shifted right, unjoined): the S4 `marker` key was a 16-px `map.bmp` tile at x 572 (just the
  room under the player on 1F), whose follower rect dragged nearby tiles only. Retail right-anchors the whole minimap
  (`0x407cac`, ENGINE-MAP) → one keyless rule: every `map.bmp` quad moves R. Checked on dungeon0-floors-save 1F–3F.
- **Dialogue standees at the screen edges** (`bmp/ivent/NNname_NN.tga` + the emote marks `giku` / `tameiki`): L / R
  by their centre (a 290–350 band stays C), so the picture is cut by the real screen edge as at 4:3, not by the 4:3
  column. The table glob gained `#` = one digit (a comment now needs `#` at line start or after a blank).
- **Title backdrop full width**: table action `F` (cover: full width, rows cropped evenly, no distortion) for
  `title_bg2.bmp` (640 wide, nothing to reveal) + `S` (stretch) for its `title_waku.tga` frame. Soft at 21:9 (~1.75×
  zoom): the outpainted picture is the S9 experiment.
- **unlock-menu 0.2** (owner decision: "unlock the main menu regardless of saves"): 8 rows always; NG+ / Survival
  from any slot, an empty slot = a fresh start (`../recettear-mods/docs/mods/unlock-menu.md`).
- Gates: `wide.lua` 6/6, `gfx.lua` 14/14, `hooks.lua` 11/11 (fresh run; 10/11 when run after `gfx.lua` in the same run:
  the entry observer on input_poll sees 0 hits after the lose_device test — to look at in S5), `rml det
  market-buy-display` 640×480 vs 854×480 fill IDENTICAL (RNG `754817b6`).
- Owner's first launch was slow, later ones normal: likely the play copy's files being new on disk (cold file cache,
  Defender's first scan of the copied exe / data / d3d8.dll) — not measured; the loader has no first-run-only work.

## S3 result (2026-11-26)

Gate: wine 1080p 2× (game buffer 2880×2160, pillarboxed 1440×1080) title / shop (day2-shop f1500–4300) / dungeon +
counter + guild (dungeon0-wipe f3000–5900) looked at ✅, same frames at retail size d3d8 vs d3d9: 0–24 px of 786k
differ ✅; cutestation (Steam exe, real GPU): windowed 1080p 2×, borderless 2×, exclusive 2× + minimize/restore —
all up, shots fine ✅; `rml det market-buy-display --cfg-a backend=d3d8 --cfg-b backend=d3d9` IDENTICAL, and vs
`backend=d3d9 width=1920 height=1080 scale=2` IDENTICAL outside the render-size fields ✅ (RNG `754817b6` @f1640
on all); `tests/lua/gfx.lua` 14/14 incl. a device loss through retail's own Reset path ✅; `hooks.lua` 11/11 on d3d9 ✅.

Built: vendored d3d8to9 (`core/d3d8to9/PATCHES.md`), `core/d3d9_shim.c` (the game's back buffer = our game-size
target + D24S8; halving + bilinear StretchRect into the real back buffer; Reset releases / rebuilds), `core/gfx.c`
(cfg → window style/size, `0x5cbc04/08`, present params; settings in `core/gfx.h`), `core/overlay.cpp` (ImGui 1.91
DX9 + Win32, F10, the loader panel; eats the pad mask while typing), Lua API 1.2 (`mod.screen.info / shot(path,
which) / lose_device / resets`). Tools: `rml det --cfg-a/--cfg-b/--reuse`, `tests/lockstep/env-d3d.txt` (D3D caps
copies, structural) + `env-size.txt`, `rml shot --game`, `rml up --screen`, `tests/mods/shot_frames`,
`tools/win_steam.py` (cutestation one-shot runs, `--frames`, `--alttab`).

Deviations / moved:
- **D3D9, not D3D9Ex**: Ex forbids the MANAGED pool D3DX8 uses for every texture. FLIPEX / Ex pacing → S10.
- **Exclusive alt-tab on Win11 never loses the device** (fullscreen optimizations); the reset path is proven with
  the fake loss instead. Live **mode switch** (change resolution / mode while running) → S5 (the display mod
  applies settings through retail's Reset path; the shim already rebuilds from `g_gfx` on Reset).
- **Windowed at monitor size** can't exist (Windows caps the frame): the output follows the real client (logged);
  full-monitor = `display=borderless`.
- **Picture stays 4:3** (pillarbox) until S4. The fixed 1280×256 blur RT isn't scaled (looks unaffected).
- **Pacing**: retail's own (QPC busy-spin) + `vsync`; no frame cap of ours yet (S10).
- **ImGui mod panels** (`mod.ui`) not exposed yet → S11; the overlay has the loader's own panel only.
- `chain=` / `chain9=` (DXVK, ReShade) not exercised — the code path is the S1 one with a d3d9 twin.
- Under wine the 2× buffer renders on llvmpipe at ~10 fps: replays at 2× are minutes, not seconds.

## S2 result (2026-11-26)

Gate: `rml det market-buy-display --mods hello --end-at 1640 --also-dump 300,900` → IDENTICAL ✅ (0 diffs at
3 dumps, all per-60-tick hashes equal); unlock-menu ✅ with two documented deviations (below); NG+ save loads
with no mod ✅; `tests/lua/hooks.lua` 11/11 ✅; native ABI 1.1 ✅ (native_hello). Lockstep reproduces rhost's RNG
trajectory on `market-buy-display` (openrecet in-process-retail-host.md §13); record → replay verified
(xdotool keys into Xvfb).

Built: `core/callsite` (E8 redirects; the loader's own engine hooks all use it — the MinHook frame hook is
gone), executor events, `core/input`, `core/lockstep`, `core/sym` + `tools/symgen.py`, `mod.game.title/save/
scene`, `rml tap/test/det/diffdump`, `--movie/--record`. Mods now init at CreateDevice (the title rows are
built before tick 1).

Deviations / moved:
- unlock-menu `@fresh` shows **7** rows, not 8: LOAD GAME stays hidden with no save (retail rule; a LOAD with
  nothing to load is no feature). 8 rows with any save.
- **Survival from a non-cleared save is not offered**: retail's Survival confirm re-checks GAME_MODE 3 on the
  source bank; bypassing it means editing the save (invariant 8). NG+ from any save works. Option (b) (a fresh
  NG+ / Survival with no source bank) still needs the owner's decision + RE of `0x4864fd` / `0x49d55c`.
- Host unit tests (sotes `core/test/`) not forked: the real-exe `rml test` covers the registry instead.
- Movies carry pad masks + ESC only; mouse / raw keys (S6–S7 input mods) are not recorded yet.
- Steam exe + cutestation: not re-run this session (wine attach path unchanged; RAM still provisional).

## Risks to watch

- **d3d8to9 fidelity** with D3DX8-created textures / colour keys / render-target copies (`CopyRects`) —
  S3 keeps `backend=d3d8` as the escape hatch.
- **Lockstep on the real exe**: rhost proved retail deterministic in-process; the real exe adds worker-
  thread loads and the QPC clock. The lockstep clock hook + waiting for loads must reproduce that (S2).
- **HUD anchoring** is heuristic by nature; an explicit per-texture table is the fallback (S4).
- **Recolour segmentation** of anti-aliased truecolour art: soft masks, human-checked (S8).
- **Free camera / FP show the dioramas' missing sides** — clamp ranges per room; accept as a known look.
- **Windows RAM**: assumed fine (memslammer 2 h clean; opensummoners' long tests still failed there) — an odd
  cutestation-only result → suspect the RAM, re-run on wine.
