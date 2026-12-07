# Mod format (draft — S0; becomes the contract as sessions land)

Same shape as sotes-mod-loader's MOD-FORMAT (read it for anything not overridden here). A mod is a folder
`mods\<id>\` beside the exe with `mod.toml` + `init.lua` (Lua) or a `mods\<id>.dll` (native,
`RmlModInit(const RmlApi*)`).

## `mod.toml`

```toml
[mod]
id           = "free-camera"
name         = "Free Camera"
version      = "0.1.0"
description  = "…"
authors      = ["…"]
target_games = ["recettear_steam_en_1108"]
render_only  = true        # NEW: held to the lockstep gate (no sim-state change)

[loader]
api          = "1.5"       # 1.1 = S2 (callsite, input, sym, lockstep, on_tick/on_render/on_present, game.title/save/scene);
                           # 1.2 = S3 (mod.screen.info / shot(path, which) / lose_device / resets)
                           # 1.3 = S4 (mod.screen.draws / reload_hud; info.view_w / aspect / wide)
                           # 1.4 = S5 (mod.gfx.apply / modes / monitor / wanted, mod.ui.native, mod.assets.slot / path,
                           #           mod.game.options)
                           # 1.5 = S6 (mod.game.camera)
                           # 1.6 = S7 (camera.set_projection / yaw snap / add_mode order, mod.game.party,
                           #           scene.submenu / free_roam)
                           # 1.7 = S7.1 (mod.input.block)
                           # 1.8 = S8 (mod.assets.recolor / recolor_set / reload / hash / stats; ui rows swatch / alt,
                           #           page.draw)
                           # 1.9 = S10 (mod.gfx.interp / interp_set / interp_replay / interp_draws / interp_trace)
                           # 1.10 = S10.1 (camera add_mode{late}, mod.input.mouse_pending, mod.gfx.interp_view)
                           # 1.11 = S11 (mod.ui panels / windows; mod.game items, inventory, shop, customers, dialog,
                           #           audio, guild, encyclopedia, news, calendar, dungeon, actors)
                           # 1.12 = S13 (mod.store; mod.config presets / choice / scope / page; mod.ui.native pause-menu
                           #           pages, page.width / on_open / hidden, on_draw; customers.slot / reputation /
                           #           budget / roster)
                           # 1.13 = S14 (customers.on_deal / combo; mod.game.orders, mod.game.time; mod.ui.native
                           #           toast, on_draw(fn, "map"))
                           # 1.14 = S15 (save.run / slot_run / same_run / last_slot / free / cursor / set_cursor,
                           #           save.on_picker / on_overwrite)
                           # 1.15 = S16 (customers.limit; items.stats / stats_text / on_window; news.text +
                           #           active().text / rate / last_day; ui.native on_draw(fn, "guild"))
                           # 1.16 = S17 (assets.load / free; customers.portrait / on_combo_break; orders.late_pickups;
                           #           dungeon drops / bosses / boss_floor; camera.project; party.set_alpha;
                           #           ui.native on_draw(fn, "dungeon"); mod.game.text; mod.game.events)
                           # 1.17 = S18 (customers.gear / can_wear / retail_equip / on_want / on_equip; debt.scale;
                           #   time.short_trips; inventory.discard_at_home; shop.fix_window_table / table / tier; mem.thunk;
                           #   guild.recipe / fusion_plan / fusion_policy / on_fusion_box; debt.add / on_short)
                           # 1.18 = mod.input.gamepad / XPAD (XInput sticks, triggers, buttons)
                           # 1.19 = dungeon floor_end / hold_floor_end / snapshot / restore / reload_floor;
                           #        ui.native yes_no / yes_no_poll / yes_no_up (retail's Yes / No box)
                           # 1.20 = first-time setup ([setup] + setup.lua, mod.setup, mod.data_dir), mod.fs,
                           #        mod.steam, mod.image (S20, from sotes 1.11 + needs_steam_app lists)
min_version  = "0.1.0"

[presets]                  # optional, in menu order: id = "Label" (1.12)
classic = "Classic+"

[config.fov]               # schema → mod.config + the launcher + native options pages; ONE key per line
type = "float"             # bool | int | float | string (1.12: a string with values = [...] is a choice; labels = [...])
default = 100.0
min = 70.0
max = 130.0
step = 5                   # int / float rows (1.12); unit = "%" is appended to the shown value
label = "Field of view"
description = "One line under the page"  # 1.12 (the launcher's tooltip too; `help` overrides it in game)
scope = "save"             # 1.12: kept in the save's mod data (mod.store) while a game runs; rml_mods.cfg at the title
hidden = true              # 1.12: not on the generated page
preset_classic = 90.0      # 1.12: this setting's value in preset `classic` (default: `default`)
```

`requires` (other mods + versions) as in sotes 1.11.

## First-time setup (API 1.20; sotes 1.11 + lists)

A mod that needs to prepare data once — typically: find another game the user owns, read its files, convert them —
ships **`setup.lua`** beside `init.lua` and describes the step in `mod.toml`:

```toml
[setup]
version = "1"        # bump to make the step run again (new conversion, new files)
summary = "Finds your Steam copy of X, reads ..., writes ... to mod_data\\<mod>. Changes nothing else."
# another game as the data source (optional): one app, or a list tried in order (first found wins)
needs_steam_app = [1381770, 203510]               # or = 1381770
needs_dir       = ["sotes", "Fortune Summoners"]  # steamapps\common\<dir> fallback; parallel to the apps, or one for all
needs_marker    = "sotes.exe"                     # a file that must exist in the folder; parallel list or one for all
needs_config    = "source_dir"                    # the mod's config key naming the folder by hand (set = no check)
```

At bring-up (the game's main thread, inside its first `Direct3DCreate8`: the window exists, no device yet; the game
waits), per Lua mod with a `setup.lua` whose `mod_data\<mod>\setup.state` doesn't match `[setup] version`:

1. **Source check** (`needs_steam_app`): the loader's own finder (`mod.steam.app`, no mod code runs) tries each app —
   its appmanifest in any library, else `needs_dir` under `steamapps\common` — with the marker.  None found and the
   `needs_config` key unset → the mod stays off with **one log line, no dialog** (checked again every start).
2. **Consent**: a top-most dialog owned by the game window names the mod, its author, its folder and `summary`, with a
   **security warning** (mods are programs with the game's access to the computer).  *No* (the default button) = the
   game starts **without that mod** and asks again next time.  Nothing of the mod has run at that point.
3. On *Yes* `setup.lua` runs in the mod's env behind a progress window: `mod.setup.progress(frac[, text])`.  The game
   is not up: use `mod.fs`, `mod.steam`, `mod.image`, `mod.config`, `mod.log` (no `mod.store`; engine calls / hooks
   don't belong here).  Write results to **`mod.data_dir`** (`<game>\mod_data\<mod>\`, outside the mod's folder so
   updates keep it).
4. Success (no error, not `return false[, why]`) is recorded in `setup.state`; `init.lua` is then deferred as usual.
   An error shows the message, skips the mod this session and offers the step again next start.

`mod.setup` = `{ done, needed, running, version, progress, source }` (`source` = `{appid, dir}` of the app the finder
picked, or `{dir}` from `needs_config`; set in setup.lua and in init.lua of that session).  `init.lua` should start
with `if not mod.setup.done then return end` when it depends on the data.  Older loaders ignore `[setup]` (and run
`init.lua` at once): declare `[loader] api = "1.20"`.

**Automation / tests only:** `rml_loader.cfg` `setup_trust = <mod>,<mod>` (or `*`) runs those setups without the
dialog (and without the error box) — never ship a cfg with it.  `RML_STEAM` (env, `:`/`;`-separated folders; unix
paths become wine `Z:` paths) adds Steam roots / libraries to the finder.

```
mod.fs      exists(p) / is_dir(p) / size(p) / read(p[, off[, len]]) → bytes | nil, err / write(p, data) (parents made) /
            list(dir) → {{name, dir, size}} sorted / mkdir(p) (recursive) / remove(p) (file or empty folder) /
            join(a, b, …), .game_dir (trailing \)
mod.steam   root() / libraries() / app(appid[, {dir = "Folder", marker = "file.exe"}]) → {dir, library, name, appid} | nil, why
            / hint(path).  Looks in: hints, the registry, the library this game is in, Proton's
            STEAM_COMPAT_CLIENT_INSTALL_PATH / STEAM_COMPAT_LIBRARY_PATHS, RML_STEAM, ~/.steam/steam,
            ~/.local/share/Steam, the Flatpak Steam (through wine's Z:), Program Files; + libraryfolders.vdf of each
mod.image   new(w, h) / decode(bytes) (BMP 8 / 24 / 32, TGA 24 / 32 raw or RLE, 8-bit grey) / quantize(img[, {colors,
            alpha}]) → indexed {w, h, pal[0..255], px} / pack_indexed / unpack_indexed;
            img.w / h / px (RGBA, top-down); img:get / set / crop / blit / flip_h / scale / key(r, g, b[, tol]) / bounds;
            img:tga([{rle, bottom_up}]) → a 32-bit TGA (alpha kept: what retail's loader reads for UI pictures);
            img:bmp([key]) → a 24-bit BMP (transparent pixels → key colour, default magenta)
```
Test: `tests/mods/setup_*` + `tests/lua/setup.lua` (TESTING "Commands (S20)").

## API surface (S = session that lands it; ✅ = landed)

Native mods: `rml_mod_api.h` (`RmlApi`, append-only; API 1.1 added `on_tick/on_render_post/on_present`,
`callsite_add/calls_to`, `sym_va`, `input_pad/consume/inject` — guard on `struct_size`).

| namespace | contents | S |
|---|---|---|
| `mod.log/name/dir/config` | logging, identity, settings | S1 |
| `mod.config` | `get(key)`, `set(key, v [, "global"])`, `schema()` → schema, order; 1.12: `presets()` {id, label}, `preset()` (the preset every visible setting matches, else `"custom"`), `apply_preset(id)`, `preset_value(id, key)`, `on_change(fn(key, value))`, `row(key)` (a `mod.ui.native` row for one setting), `page{title, menu = "options", keys, preset_row, preset_label, preset_help, width}` → the generated page: a Preset row (when the mod declares presets) + one row per setting (bool ON / OFF, choice labels, int / float steps; `hidden` left out) | S13 ✅ (tests/lua/store.lua) |
| `mod.store` | per-save mod data, save.dat untouched: `get(key [, default])`, `set(key, v)` (nil / boolean / number / string / tables of those, copied in), `all()`, `clear()`, `active()` (a game is running), `on_load(fn(reason, slot))` — `"load"` (a save was loaded), `"new"` (the title: empty), `"restore"` (retail put a bank backup back), `info()` {slot, stale, reason, loads, saves, dir}. One text file per save slot beside save.dat (`rml_saves\slot_NN.txt`, data only, parsed by the loader), written at retail's own save `0x4905a8(slot)` and read at its load `0x490259(slot)`, stamped with the bank checksum: a slot saved without the loader has another checksum ⇒ the file is ignored (`stale`). 1.14: the file also names the run (`mod.game.save.run`); the store is built at the first safepoint whether or not a mod is installed. The table follows retail's bank backups (`0x47f172 / 0x47f1a0`), so a save made inside a dungeon stores the pre-dungeon table like retail stores the pre-dungeon bank; Clear Save Data removes the files. A New Game starts empty; New Game + / Survival start with their source save's table (the picker loads that bank first) | S13 ✅ (tests/lua/store.lua) |
| `mod.edition`, `mod.packaging` | `"en-1.108"` (hash of the live `.text`) / `"unknown"`; `"steam"` \| `"unpacked"` | S1 |
| `mod.on_frame(fn)`, `mod.main(fn)`, `mod.frame()` | per rendered frame (render call site, pre); one-shot queue; frames since armed | S1 ✅ |
| `mod.screen.shot(path [, "output"\|"game"])`, `mod.screen.presents()` | the next Present → 24-bit BMP: the output (default; what the user sees, incl. the overlay) or the game buffer (render-scale resolution; d3d9); Present count | S1, S3 ✅ |
| `mod.screen.info()` | the graphics layer's resolved settings: `backend` 8/9, `display`, `out_w/h` (real back buffer), `base_w/h` + `off_x/y` (the picture in it), `scale`, `game_w/h` (the game buffer), `view_w` (retail's 4:3 view width = `0x5cbc04`; `0x5cbc08` = `game_h`), `aspect`, `wide` (widescreen remap on), `vsync`, `refresh`, `depth24`, `overlay`, `retail_w/h` | S3, S4 ✅ |
| `mod.screen.draws([filter [, raw]])` | widescreen: the previous frame's 2D quads `{path, kind, act, n, x0, y0, x1, y1}` (virtual 640×480, before the remap; `act` C centred / S stretched / L R anchored; consecutive same-texture quads merged unless `raw`; `filter` = path substring) — the HUD-table inventory tool | S4 ✅ |
| `mod.screen.reload_hud()` | re-read the HUD anchor table (`rml_hud.txt` in the game dir, else the built-in `profiles/en-1.108/hud.txt`) | S4 ✅ |
| `mod.screen.lose_device()`, `mod.screen.resets()` | test hook (d3d9): the device reports lost until retail's own path Resets it; Reset count | S3 ✅ |
| `mod.mem` | guarded `read_/write_{u8,u16,u32,i8,i16,i32,f32,f64,ptr}`, `read_bytes/read_cstr/write_bytes`, `readable/writable`, `patch`, `scan`, `module/reloc/base`. Per-mod switch: rml_mods.cfg `rml.enabled.<id> = false` = installed but not loaded (the launcher's checkbox). Guards: the exe's own sections answer from a table (no syscall), other addresses cost a `VirtualQuery` each | S2 ✅ |
| `mod.sym` | `va(name)` (nil = unknown / hash mismatch), `info(name)`, `find(lua_pattern)`, `name_at(va)` → name, offset, `get/set(var)` typed; 48 functions (profiles/en-1.108/functions.tsv, body hash checked at bring-up) + 260 vars (openrecet vars.json) — `tools/symgen.py` | S2 ✅ |
| `mod.hook` | `entry(va, fn(ctx))` Tier-1 observer; `typed(va, "int __cdecl (void)", {pre, post})` Tier-2 (ctx.args, ctx.ret, ctx.blocked); `callsite(site_va, {pre, post, prio})` one E8 call (ctx = registers, writable; `ctx.skip` in pre = don't call); `calls_to(target)` → sites; `remove(h)` | S2 ✅ (tests/lua/hooks.lua) |
| `mod.on_tick(fn)`, `mod.on_render(pre, post)`, `mod.on_present(fn)`, `mod.tick()` | after each sim_a (game tick) / around render / before Present; game ticks since armed | S2 ✅ |
| `mod.input` | `key(vk)`, `pressed(vk)` (this frame), `mouse()` {x,y,dx,dy,buttons,wheel}, `capture(bool)` (raw deltas), `mouse_pending()` {dx, dy} (motion since this tick's latch — per-refresh cameras, 1.10), `pad()` (real mask), `mask()` (what the game got), `consume(bits)` / `inject(bits)` (next poll only), `block(vk, on)` (while the key is down, the bits retail's own bindings give it are cut at the same poll: API 1.7), `PAD.{R,L,U,D,A,B,C,X,Y,S1..S5}`, `gamepad()` → nil or {lx, ly, rx, ry (−1..1, up +, deadzoned), lt, rt (0..1), buttons, pressed (this tick), slot} from the first XInput pad (retail's DirectInput reads no right stick / triggers; API 1.18), `XPAD.{UP,DOWN,LEFT,RIGHT,START,BACK,LS,RS,LB,RB,A,B,X,Y}` | S2 ✅ |
| `mod.lockstep` | `active()`, `frame()`, `hash()`, `dump(path)` (rml_loader.cfg `lockstep=1`; core/lockstep.h) | S2 ✅ |
| `mod.gfx` | `apply{display, width, height, scale, aspect, vsync, refresh, fullbg, hud}` → ok, `"live"` \| `"reset"` (strings as in rml_loader.cfg; width = height = 0 = the mode's default; device settings land through retail's own Reset a few frames later, d3d9 only — nil + reason on d3d8); `modes()` {w, h, hz}; `monitor()` {w, h, hz}; `wanted()` {display, width, height, aspect, fullbg, hud, pending} | S5 ✅ |
| `mod.gfx` (high refresh) | `interp()` {on, recording, census, fps (0 = 60 / −1 = auto / N), hz, frames, replays, presents, real_presents, late, draws, matched, lerped, snapped, conflicts, cmds, bytes, alpha, ms_replay, now, t_ms, tick_ms, notes}; `interp_set{fps = 0\|N\|"auto", census, maxd, twod, sync, margin}` (live, no Reset); `interp_replay(α [, shot [, which]])` (replay frame k at α and present it now; α < 0 = the target as is); `interp_view(fn)` (fn(alpha) → eye xyz, target xyz per replay; the camera binding owns it, 1.10); `interp_draws("cur"\|"prev")`, `interp_trace(n)` {t, alpha, frame} — tests / diagnostics. Above 60 Hz the loader presents replays of the recorded D3D9 frame with matched draws lerped (core/interp.h); `mod.on_present` stays once per game frame (not per replay) | S10 ✅ (tests/lua/interp.lua) |
| `mod.assets` | `slot(path)` (retail's texture slot {tex, w, h} holding that UI picture now, or nil), `path(tex)` | S5 ✅ |
| `mod.assets` | 1.16: `load(path, w, h)` → slot, {x0, y0, x1, y1} (the opaque rect of a 32-bit picture, else nil) \| nil, err — any game picture loaded on demand through retail's own loader (loose file, then the archives; recolour sets apply) into a loader-owned slot (group 0x52, never freed by retail); a missing file or a nearly full texture table returns nil instead of retail's MessageBox; the same path again = the slot it is in. `free(slot)` (retail's free: release + unregister). Main thread; 32 slots | S17 ✅ (tests/lua/rebalance.lua) |
| `mod.assets` | `recolor(id, rules_text)` → regions {{id, name}…}, image globs (or nil, err): a recolour set from rules (core/recolor.h grammar: colour seeds in LAB + per-image rects — never pixels); `recolor_set(id, {region = "#rrggbb" \| false})` (regions left out stay original; no region on ⇒ D3DX gets the original bytes); `reload(glob)` → slots reloaded (retail's own free 0x4718d2 + loader 0x47193c, same slot; main thread); `hash(path)` (FNV of the resident texture's texels — tests); `stats()` {textures, transforms, transform_ms}. The transform runs in C on the loading thread (Lua can't run there): a Lua `transform(fn)` is not offered | S8 ✅ (tests/lua/wardrobe.lua) |
| `mod.assets` | `replace(path, file)`, `extract(path)` (bytes from the user's archives), `setup` | S9 |
| `mod.ui.native` | `page(menu, title, rows)` — menu `"options"` (title + pause Options) \| `"title.options"` \| `"pause.options"`; rows: `choice{label, values, labels, get, set, wrap, help, enabled}`, `button{label, activate, help, center}`, or a raw `{label, value(), step(dir) → false = no change, activate(), help (string \| fn), enabled(), swatch() → argb (a colour box left of the value, 1.8), alt() (Button 3, 1.8)}`; the returned page's `draw(slide_x, base_y, row)` draws extra art beside the panel (1.8); the page grows a header row (Up from the first row; Left / Right switch pages); `state()`, `pages()`. Drawing (inside retail's scene only — e.g. a call-site post on a render function): `text(x, y, s, argb, scale, align 'l'\|'c'\|'r', op 'x2'\|'x1')`, `measure(s, scale)`, `quad(slot, x, y, w, h, l, t, r, b, argb)`, `fill`, `art(name, …)`, `panel`, `plate(cx, y, w, title)`, `help_box(x, y, lines)`, `swatch`, `se(id)`, `slot(path)` — virtual 640×480, retail's own 0x404efc / 0x47ca05 calls. 1.12: `page("pause", title, rows)` = a page under the pause menu's own entry (one entry for every mod, before Exit Game; labelled with the page's title when there is one page, else "Mods"; `pause_label` overrides; several pages = a header row with Left / Right); any page: `.width` (panel width, default 320), `.visible` (1.13: rows shown, 1..6 — fewer rows leave room under them), a row's `help` may be a list of lines (1.13: drawn bottom-up at 0.8, 18 px apart), `.on_open(page)` (each time it comes up: rebuild `.rows` there), `.hidden` (off for now); `on_draw(fn)` = fn() after the house's 2D pass (shop / counter / haggle HUD; render only); painted labels (text as a texture in the style of the game's menu art, `core/label.c`: GDI face, vertical gradient, dark edge, drop shadow): `label(text [, style])` → {slot, w, h} (cached), `draw_label(l, cx, cy [, argb, scale])`, `STYLE.menu / menu_sel` (the pause list's look; style = {face, px, weight, italic, fat 0..4, top, bottom, edge_rgb, edge, shadow}) — the pause entry's label is drawn this way; 1.13: `toast(text | parts [, {ticks = 210, x = 320, y = 96, style, id, gap = 14}])` — a painted line that fades by itself (same `id` replaces; several stack upward; `toasts()`); parts = {"text" | {text, style}, …} = several labels on one line, each in its own style, `STYLE.toast`; `on_draw(fn, "map")` = after the town map's render; 1.15: `on_draw(fn, "guild")` = after the Market / Merchants' Guild scene (`0x494a73`); `anchored(side, fn, …)` — run fn with its quads anchored to the `"L"` / `"R"` screen edge in widescreen like retail's HUD pieces (`mod.screen.anchor(side \| nil)` underneath: always reset) | S5, S13, S14 ✅ |
| `mod.ui.native` | 1.16: `on_draw(fn, "dungeon")` — before the dungeon HUD (a pre on `0x40a765`'s call of `0x407cac` at `0x40a9e0`: 3D done, 2D states set, minimap / enemy plate not drawn yet) | S17 ✅ |
| `mod.ui` | ImGui in the dev overlay (F10; sotes' API, `core/ui_imgui.cpp`): `panel(name, draw)` (a section in the loader window), `window(name, draw)` (its own window), `remove(name)`, `open(name [, on])` (windows), `show([on])` (the overlay), `list()`, `last(name)` {builds, dead, lines} (tests), `stats()` {build_ms, lua_ms, draw_ms, builds, draws} (means over the last second). Widgets inside `draw` (each returns its new state; inert outside a build): `text / text_disabled / text_wrapped / text_colored(r,g,b,a,s) / bullet`, `separator / spacing / same_line`, `button(label [, w, h])`, `small_button`, `checkbox(label, v)` → v, changed, `slider_int / slider_float(label, v, lo, hi)` → v, changed, `progress(frac [, text])`, `tree(label, fn [, open])`, `table(id, headers, rows)`. Draws run on the engine thread at the overlay's Present, once per game frame (60/s; the presents between two frames redraw the same UI), so read game state freely; one that raises is disabled + logged | S11 ✅ (tests/lua/ui_imgui.lua) |
| `mod.game.title` | `codes()`, `cursor()`, `page()`, `unlock_mask()` (runs the scan), `rebuild()`, `picker()`, `CODE.*` | S2 ✅ |
| `mod.game.save` | `bank(i)` {occupied, gold, game_mode, day, clear_item}, `occupied()`, `checksum(i)` → stored, computed, `slot()`, `bank_va/work_va`, `finished()` (restamp: S11). 1.14: `run()` → {id, start = new / ng_plus / survival / continue / unknown, slot (last loaded / saved; nil before the first save), slots} or nil at the title — the run id is minted when a game starts, kept in the slot's mod.store file and read back on Continue; `slot_run(i)` (the run id beside slot i, nil if none / stale), `same_run(i)` (slot i holds this game: loaded / saved this session or its file names the run), `last_slot()` (header `0x56e578c`, retail's first cursor), `free([from])` (first empty slot), `cursor()` / `set_cursor(i)` (the save picker's, + its top row); `on_picker(fn(e))` e = {where = pause \| ending, cursor, run} → a slot to start on; `on_overwrite(fn(e))` e = {slot, bank, same_run, where, run} → {text (≤ 2 lines, ASCII), no (cursor on No)} replaces retail's "Overwriting file. Are you sure?" box; first answer in load order wins | S2, S15 ✅ (tests/lua/save.lua, save_ending.lua) |
| `mod.game.scene` | `id/name`, `dialog`, `mode`, `stage`, `stage_class`, `loading`, `paused`, `in_cinematic`; `submenu()` (cc04: 1 = a table's display menu), `free_roam()` (house, cc08 1 / 4, no display menu / dialog / cinematic) | S2, S7 ✅ |
| `mod.game.camera` | house camera: `eye() / target()` {x,y,z}, `yaw() / yaw_target() / fov() / distance() / height()`, `retail_mode()` (0 / 2, the save's dword), `mode()` (0 / 2 or the mod mode's name), `modes()`, `house()`, `active()` (a mod mode in charge of the free-roam camera now), `add_mode{name, on_enter, on_leave, on_tick(active) (each tick, before the sim), pose(p) → true (p.eye / p.target edited in place after retail's pose; p.yaw, p.R, p.H), draw() (house 2D pass)}` — mod modes follow retail's 2 in the Button-4 cycle, the dword stays 2; `set_mode(name \| nil)`; `set_yaw_offset(rad [, snap])` (steers retail's yaw target: movement follows, retail's value back on leave / in cinematics; snap = the yaw too, no step); `set_projection{hfov \| fov, near}` / `projection()` (the house 3D pass while the mode is active; nil = retail's); `add_mode{…, order}` (cycle position, default 100); a mode's `on_tick` runs before the yaw update; last mode in `rml_mods.cfg` `rml.camera_mode`, restored at the first house tick; modes may add `late(p)` → true (1.10): called per display refresh above 60 Hz with p.eye / p.target = the mode's pose lerped between the last two frames at p.alpha and p.yaw = the frame's yaw; the loader builds the view as retail does (0x40120c's D3DX calls on its own buffers) and puts it on every draw that used the house view — mouse look at the display rate, render-only. | S6, S7, S10.1 ✅ |
| `mod.game.party` | `pos(slot)` (0 Recette, 1 adventurer, 2 Tear), `facing()` / `set_facing(rad)` (walks along (sin f, cos f); the camera's forward = facing −yaw), `octant()`, `sprite_top(slot)` (world units), `hide_self(on)` / `hidden()` (her billboard + shadow, render only) | S7 ✅ |
| `mod.game.options` | `get(k)` / `all()` / `max(k)`: music / sound / voice (0..9), message_speed (0..2), skip_unread (0..1) — retail's save-header fields | S5 ✅ |
| `mod.game.draw2d/font` | → `mod.ui.native.quad / text / measure` (one drawing module) | S5 ✅ |
| `mod.game.items` | `count()`, `record(slot)` / `get(id)` {slot, id, category, sub, price, atk, def, matk, mdef, audience, rank, attr, equip, stock[9], name, plural, desc{2}}, `slot(id)`, `find(pattern)` → ids, `handle(h)` {id, plus, unappraised, own, raw}, `make(id [, plus])`, `name(h)` (as retail prints it: `Slime Fluid+2`; unappraised = its `???` record), `category_name(c)` / `category_tag(c)`; 1.15: `stats(h)` {atk, def, matk, mdef} (retail's `0x48093f`: record stats, +N on the largest positive one), `stats_text(h)` ("DEF+2 MDEF+2", the Item Details wording; nil when all 0), `on_window(fn(e))` — after retail's item window `0x469b3a` printed a description: e = {handle, id, plus, unappraised, gear (id < 3000), x, y (box origin: description rows y + 368 / 394, price row y + 420, trend y + 446; "Number possessed" at x + 304), priced, mode, colour}; render only | S11, S16 ✅ (tests/lua/classic_rest.lua) |
| `mod.game.inventory` | `count()`, `storage()` / `bag()` → {id, plus, name, raw, index, …}, `bag_size()`, `has(id)`, `raw(i)` | S11 ✅ |
| `mod.game.shop` | `grid()` (items on display: {cell, row, col, id, plus, name, raw}), `cell(row, col)`, `tables()`, `tier()`, `table_kind()`, `table_origin(t)`, `vending(t)` {item, stock}, `today('sold'\|'bought'\|'found')` (raw), `open()` | S11 ✅ |
| `mod.game.customers` | `current()` {id, name, kind, kind_name, state, state_name, item, item_name, ask, base, unit, qty, offer, target, work, floor, round, patience, cursor, line} or nil; `record(id)` {name, budget_lo/hi, gullibility, initial_pct}; `closeness(id)` → closeness, level; `grade()` (retail's 0x460672: 1 accept, 2 counter, 0 no); `queue()` ({customer, orderee, kind, item, qty, days}; 1.13 fix: qty and days were swapped), `eligible()`, `served()`, `state()`, `active()`, `STATES`, `KINDS`; 1.12: `slot(id)` (the customer's roster slot — `closeness(i)` takes a SLOT, not an id), `reputation(id)` {slot, points, level 0..10, hearts 0..8, to_next}, `budget(id)` (retail's `0x45ecc0`), `roster()` (every record in use with all of these); 1.13: `combo()` (the first-offer streak); 1.16: `portrait(id, pose)` → "bmp/ivent/03lui_00.tga" (the dialogue standee, 512 × 512; record +0x44); 1.15: `limit()` → {max, budget, qty, kind, ask, over} — the budget check the customer in service runs on your price (requests and order returns: `(float)budget·N·1.2 >= ask`, the budget after a third offer's −1), nil for deals without one; `on_deal(fn(e))` — one event per price decision, read back after the tick that made it (nothing hooked inside the machines): e = {customer, name, slot, kind, kind_name, item, price, base, target, round (1 = the first offer), outcome `"accept"` \| `"counter"` \| `"walk_out"` \| `"over_budget"`, leaving, rep (points gained / lost), points, level, level_up, third_round, grade (accept: 1 just, 2 near, 0 plain), xp {total, just, near, combo}, combo, combo_lost, gold, scripted}; an accept fires when it is paid (EXP rows and gold final), the others at the decision | S11, S13, S14, S16 ✅ (tests/lua/world_deals.lua) |
| `mod.game.dialog` | `active()`, `state()`, `script()` → group, num; `line()` {first_row, rows, revealed, reveal, speaker, portrait} or nil; `row(r)`, `rows()`, `bubble()`; acts: `start(group, num [, mode])` | S11 ✅ |
| `mod.game.audio` | `bgm()`, `bgm_name([t])`, `bgm_file(t)`, `volumes()`, `TRACKS`; acts: `play_bgm(t)` (retail's selector re-picks on the next scene change), `play_se(res)`, `play_file(path)` (the voice slot), `fade_out(d)` | S11 ✅ |
| `mod.game.guild` | `here()`, `market()`, `mode()` / `mode_name()`, `cursor()`, `list_cursor()`, `fusion_cursor()`, `quantity()` {qty, unit, item, max}, `options()` (types: `OPTIONS`), `stock(slot)` → count, timer, `expansion_cost(tier)`, `recipes()` | S11 ✅ |
| `mod.game.encyclopedia` | `open()`, `cursor()` {category, row, col, top, rows, detail}, `categories()`, `completion()` → seen, total (the page's), `seen(id)` (persistent flags) | S11 ✅ |
| `mod.game.news` | `active()` {item, id, trend, days, body; 1.15: text (the item spliced in), rate (−2..2, 0 = a fad), last_day}, `headlines()`, `booms()` {item, ttl}, `definition(id)`, `trend(h)` (retail's −2..1; writes the debug-text scratch); 1.15: `text(body, item)` (retail's `<` splice: the item's plural) | S11, S16 ✅ |
| `mod.game.calendar` | `day()` (0-based), `time()` (`TIMES`), `game_mode()`, `payment_day()`, `payment_due([day])` (story table), `gold()`, `day_start_gold()`, `score()` → total, today; `level()` (0-based), `exp()` {exp, from, to} | S11 ✅ |
| `mod.game.dungeon` / `actors` | `here()`, `id()`, `floor()`, `leader()` {hp, sp, atk, def}, `exit_cell()`, `portal()`, `control()`; actors `list()` / `get(i)` {index, type, state, x, y, z, yaw, hp, max_hp, level, ai, age} | S11 ✅ |
| `mod.game.dungeon` | 1.16: `drops()` → {slot, id, plus, unappraised, handle, state (0 falling, 1 at rest, 2 a chest's, rising into the bag), x, y, z, reach (A takes it now)} (table `0x6956cb0`); `boss_floor()` (`0x4319d6`), `bosses()` → boss-class actors alive {index, type, hp, max_hp, bar, level, ai (8 = intro)} (`0x431990`), `hud_slide()` (`0x438b1dc`: 1 = HUD away) | S17 ✅ (tests/lua/dungeon_hud.lua) |
| `mod.game.camera` / `party` | 1.16: `camera.project(x, y, z)` → sx, sy, in_front (retail's `0x490c78`, 640×480 virtual, widescreen-corrected; call while rendering); `party.set_alpha(slot, a)` / `alpha(slot)` — party slot 0..2 (dungeon: 0 adventurer, 1 Recette, 2 Tear) drawn at alpha a (billboard colour at `0x4564d4` with z-writes off while translucent, Tear's additive glow `0x4571c7` scaled, shadow `0x45ae17` lerped to none); 0 = not drawn; render only | S17 ✅ (tests/lua/dungeon_hud.lua) |
| `mod.game.text` | 1.16: `tuto(lesson, i)` → {id, op, text, face} (Tear's lessons: 0 sell / 1 buy / 2 recommend; i = the i-th non-comment line of `data/tuto1..3.txt`; records `0x5d1fc8`), `tuto_set(lesson, i, text, expect)` (in place; the first write only if the shipped text starts with `expect`; text nil = the shipped line back), `tuto_shown()`, `tuto_addr(lesson, i)`. Rows ≈ 26 characters, `<BR>` breaks, 3 rows a box | S17 ✅ (tests/lua/text_events.lua) |
| `mod.game.events` | 1.16: `current()` {group, sub, state}, `seen(g, s)` (this game, bank `+0x2d3a0`), `seen_any(g, s)` (save.dat header), `loop()` (bank `0xb0f9`), `mode()` (`0xb759`), `held()`; `fast_forward(fn(e{group, sub, seen, loop}))` → true = this step of the script walk `0x46c320` runs as if Button 3 were held (retail's own fast-forward, only where retail allows it: seen scripts / "Unread Text Skip"; the mask is restored after the call) | S17 ✅ (tests/lua/text_events.lua) |
| `mod.game.orders` | 1.13: `get(i)` (slot 0..9) / `list()` (active, soonest first) / `due([within])` → {index, active, kind, kind_name ("scarves"), days (0 = today, < 0 late), customer, name, slot, qty}; `coming()` — pickups waiting in THIS store session's visit queue (the slot is cleared at the opening): {customer, name, kind, kind_name, qty, days, late, now}; `on_morning(fn(orders, day))` — once per new day, right after retail's countdown; `kind_name(k)`, `SLOTS` | S14 ✅ (tests/lua/world_orders.lua) |
| `mod.game.orders` | 1.16: `late_pickups(on [, {rearm = true}])` — a balance switch (changes the sim): the late visit (queue kind 4, retail's scolding `b5a8` 5) runs the pickup machine (imm `0x46331a` 05 → 04) with the customer's late line (imm `0x463daf` 16 → 18) and no reputation for the deal (the add `0x46467b` skipped); gold / EXP as usual; `rearm`: an on-time pickup that ends unpaid puts its order back in a slot, days −1 (one late visit at the next opening). Off = retail's bytes. `late_pickups_on()` | S17 ✅ (tests/lua/combo_late.lua) |
| `mod.game.customers` | 1.17: `gear(adv)` (adventurer 0..7 = customer 2..9) → {level, slots {h × 5}, keep {h × 5}} (bank + 183768 + 108·customer; −1 empty; slot 0 weapon); `can_wear(adv, slot, h)` (retail's `0x468ddc`), `same_family(h1, h2)` (`0x49ed12`), `stats4(h)`; `retail_equip(adv, h, hint)` → slot, why — the Lua mirror of the sale's decision `0x460b93` (= retail on 400 crafted sales); `on_want(fn(e))` — a shelf item the pick `0x461303` said yes to, at its budget call `0x46169c`: e = {customer, adventurer, handle, row}; false = they pass it over (budget 0, the scan goes on); `on_equip(fn(e))` — an adventurer paid (walk-in `0x465c50`, request `0x4651ea`, order `0x464850`): e = {customer, adventurer, handle, gear, hint, retail, why, path}; nil = retail, false = not worn, k = worn in slot k (both copies, h \| 0x20); `last_equip` (+ `actual` after retail ran). Change the sim when they answer | S18 ✅ (tests/lua/gear.lua) |
| `mod.game.debt` | 1.17: `due()` (the night's amount `0x74b2f4c`), `paid()` (`0x74b2f48`), `mode()`; `scale(num, den)` — every payment amount × num / den, natively at `0x48d997`'s exit `0x48da6c` (a jmp to a `mem.thunk`: the day summary runs off the engine thread, where Lua hooks don't); (1, 1) = retail's bytes; `scale_now()` | S18 ✅ (tests/lua/debt_trips.lua) |
| `mod.game.time` | 1.17: `short_trips(on)` — a dungeon run costs 1 period: the departure's `inc` (`0x45c31b`) NOPed, the map's guild gate (`0x49df15` / `0x49df18`) off only at period 3 with a stop owed; `cost(6).dungeon` follows; `short_trips_on()`. Off = retail's bytes | S18 ✅ (tests/lua/debt_trips.lua) |
| `mod.game.inventory` | 1.17: `discard_at_home(on)` — retail's Use / Throw Away (pause Items `0x47ff40`) opens in the house too (stage tests `0x47ffbe`, `0x4819a5`, `0x4819db` NOPed); the dungeon drop queue `0x438b554` is cleared at home after each tick; `discard_at_home_on()` | S18 ✅ (tests/lua/discard.lua) |
| `mod.game.shop` | 1.17: `tier()`, `table(t)` → col, row; `fix_window_table(on)` — tier 2 / 3's window table t5 (11, 0) loses its corner place to t3 (14, 1): t5's defaults → (10, 0) (`0x5cf864 + 80·tier + 40`), and a save on the bad pair is moved after its load (`0x490259`), a backup restore (`0x47f1a0`) or before a stage init (`0x436f97`); `window_fixes` | S18 ✅ (tests/lua/window_table.lua) |
| `mod.game.guild` | 1.17: `recipe([r])` → {index, output, parts {id, qty}} (records `0x9640650 + 48·r`; cursor `0x9642c30`); `fusion_plan(policy [, recipe])` → {uses {handles}, plus, short} — what Yes consumes ("retail" = `0x469155`'s rule: the exact +N left, else the smallest above, else the largest below, from a budget of 15; "plain" = the lowest +N copy); `fusion_policy("retail" \| "plain")` (the call `0x492ea4` replaced: our pick + retail's one-handle removal `0x469241`; changes the sim); `on_fusion_box(fn(e{recipe, text}))` → the box's text ("Fusing %s.<BR>Continue?", `0x434def` at `0x49302f`; two rows) | S18 ✅ (tests/lua/fusion.lua) |
| `mod.game.dungeon` | 1.17: `on_drop(fn(e))` — an enemy's drop roll (`0x42e1a6`, sites `0x42ea2b` / `0x431337`): e = {actor, type, variant, items {[0..2] = the enemy's own ids by rarity}, weights {[0..4]}}; return new weights (floats `0x438bef4`) for that roll, retail's come back after it; `on_drop_done(fn(e{…, x, y, z, boss}))` after the roll; `drop_weights()`, `drop_items(type, variant)`, `is_boss(type)` (`0x431990`), `spawn_drop(x, y, z, id [, unappraised])` (retail's `0x44b0f3`, 5 rand draws), `rand()` (retail's CRT rand `0x471084`); `on_chest(fn(e{tier, id, x, y, z, candidates {id, w}}))` → another id (the tier pick's spawn call `0x4385ea`), `chest_tier_list(tier + 1)`, `rng_state()` (`0x6023a0`, read only); `on_leave(fn(e{kind, keep_all, kept, bag}))` (the result screen's leave, before its teardown call `0x48f9da`), `keep(h)` (retail's per-item keep: brought list / found log `0x460083` / storage `0x468d22` / score `0x48f8bb`); `heal_state()` {hp, sp, max_hp, max_sp, can (the menu's Use would be allowed on the field)}, `heals(h)` → HP, SP, `is_food(h)`, `use_item(h)` (the bag's item used as the menu's Use: food `0x4849a6` / medicine `0x484bcb`, off the bag, the gain popped `0x44b1c0`) → dHP, dSP. Change the sim when used | S18 ✅ (tests/lua/drops.lua) |
| `mod.game.dungeon` | 1.19: `floor_end()` → kind (`0x438be98`: 0 in play, 1 the party fell, 2 / 3 a return), timer (`0x438be94`; 119 opens the result screen); `hold_floor_end(t)` (every tick); `snapshot()` → {dungeon, floor, stage, hp, sp, chara, bag, brought, record} (bag `0x438b5ec`[38], brought list `0x438b684`[38], the active chara's 0x6c record: level, exp, gear); `restore(s)`; `reload_floor()` → retail's own floor change to the same floor (`0x452f16(0x438b4dc, 0, 0, 0x438b4cc)`: fade, the stage loader, the boss + its intro), the floor end and the leader's down state cleared; false while a load is busy. `mod.ui.native.yes_no(text [, sel])` (retail's box `0x434def(text, 1, sel)`, rows at `<BR>`) / `yes_no_poll()` (from on_tick: nil up, true Yes, false No / Button 2; `0x434ed2(1)`) / `yes_no_up()`. Change the sim when used | S19 ✅ (tests/lua/boss_retry.lua) |
| `mod.setup`, `mod.data_dir`, `mod.fs`, `mod.steam`, `mod.image` | 1.20: first-time setup (`[setup]` + `setup.lua`; consent, progress, `setup.state`, `needs_steam_app` lists → `source`); files, the user's Steam games, true-colour images (TGA / BMP out) — section "First-time setup" | S20 ✅ |
| `mod.mem` | 1.17: `thunk(bytes)` → va: a copy in loader-owned executable memory (RWX, 64 KiB arena, never freed) for small native detours that must run where Lua can't | S18 ✅ |
| `mod.game.customers` | 1.16: `on_combo_break(fn(e))` — the Just Combo `0x730b5c4` going to 0, read after the tick (no patch): e = {reason, combo, kind, customer, state, cancellable}; reasons `haggle` (8), `over_budget` (40), `no_goods` (pickup without the goods), `no_stock` (a request answered "Nothing"), `wrong_item`, `lowball` (a seller sent away by your offer: the only way to turn one down), `overpriced`, `late`, `patience`, `later_offer`, `session` (not cancellable), `other`; a handler returning true keeps the streak (written back each tick until the visit is over) | S17 ✅ (tests/lua/combo_late.lua) |
| `mod.game.time` | 1.13: `period()` (0 morning .. 3 evening), `owed()` (a town stop will be charged on the walk home), `on_map()`, `cursor()` (the map's destination 0..6: `HOME`, `MARKET`, `MERCHANTS_GUILD`, `ADVENTURERS_GUILD`), `dest(d)` → state 0 off / 1 open / 2 highlighted, closed; `cost(d)` → {now, later, dungeon}: home = what the walk takes now; a place = what it adds to the walk home; the Adventurers' Guild = a whole run (2, or 3 with a stop owed) | S14 ✅ (tests/lua/world_time.lua) |

Acts (`dialog.start`, `audio.play_*`) change the sim: a `render_only` mod must not call them. Everything else reads.

**LuaJIT FFI in mods:** create ctypes once (`local T = ffi.typeof('void (__cdecl *)(int)')`, then `ffi.cast(T, va)`);
a declaration string per `ffi.cast` mints a new ctype each call and, in a per-frame path, fills LuaJIT's ctype table
("table overflow") within a minute.
