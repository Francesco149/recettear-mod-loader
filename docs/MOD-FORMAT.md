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
api          = "1.3"       # 1.1 = S2 (callsite, input, sym, lockstep, on_tick/on_render/on_present, game.title/save/scene);
                           # 1.2 = S3 (mod.screen.info / shot(path, which) / lose_device / resets)
                           # 1.3 = S4 (mod.screen.draws / reload_hud; info.view_w / aspect / wide)
min_version  = "0.1.0"

[config.fov]               # schema → mod.config + the launcher + native options pages
type = "float"  default = 100.0  min = 70.0  max = 130.0
label = "Field of view"
```

`requires` (other mods + versions) and `setup` (first-run asset generation, consent) as in sotes 1.11.

## API surface (S = session that lands it; ✅ = landed)

Native mods: `rml_mod_api.h` (`RmlApi`, append-only; API 1.1 added `on_tick/on_render_post/on_present`,
`callsite_add/calls_to`, `sym_va`, `input_pad/consume/inject` — guard on `struct_size`).

| namespace | contents | S |
|---|---|---|
| `mod.log/name/dir/config` | logging, identity, settings | S1 |
| `mod.edition`, `mod.packaging` | `"en-1.108"` (hash of the live `.text`) / `"unknown"`; `"steam"` \| `"unpacked"` | S1 |
| `mod.on_frame(fn)`, `mod.main(fn)`, `mod.frame()` | per rendered frame (render call site, pre); one-shot queue; frames since armed | S1 ✅ |
| `mod.screen.shot(path [, "output"\|"game"])`, `mod.screen.presents()` | the next Present → 24-bit BMP: the output (default; what the user sees, incl. the overlay) or the game buffer (render-scale resolution; d3d9); Present count | S1, S3 ✅ |
| `mod.screen.info()` | the graphics layer's resolved settings: `backend` 8/9, `display`, `out_w/h` (real back buffer), `base_w/h` + `off_x/y` (the picture in it), `scale`, `game_w/h` (the game buffer), `view_w` (retail's 4:3 view width = `0x5cbc04`; `0x5cbc08` = `game_h`), `aspect`, `wide` (widescreen remap on), `vsync`, `refresh`, `depth24`, `overlay`, `retail_w/h` | S3, S4 ✅ |
| `mod.screen.draws([filter [, raw]])` | widescreen: the previous frame's 2D quads `{path, kind, act, n, x0, y0, x1, y1}` (virtual 640×480, before the remap; `act` C centred / S stretched / L R anchored; consecutive same-texture quads merged unless `raw`; `filter` = path substring) — the HUD-table inventory tool | S4 ✅ |
| `mod.screen.reload_hud()` | re-read the HUD anchor table (`rml_hud.txt` in the game dir, else the built-in `profiles/en-1.108/hud.txt`) | S4 ✅ |
| `mod.screen.lose_device()`, `mod.screen.resets()` | test hook (d3d9): the device reports lost until retail's own path Resets it; Reset count | S3 ✅ |
| `mod.mem` | guarded `read_/write_{u8,u16,u32,i8,i16,i32,f32,f64,ptr}`, `read_bytes/read_cstr/write_bytes`, `readable/writable`, `patch`, `scan`, `module/reloc/base` | S2 ✅ |
| `mod.sym` | `va(name)` (nil = unknown / hash mismatch), `info(name)`, `find(lua_pattern)`, `name_at(va)` → name, offset, `get/set(var)` typed; 48 functions (profiles/en-1.108/functions.tsv, body hash checked at bring-up) + 260 vars (openrecet vars.json) — `tools/symgen.py` | S2 ✅ |
| `mod.hook` | `entry(va, fn(ctx))` Tier-1 observer; `typed(va, "int __cdecl (void)", {pre, post})` Tier-2 (ctx.args, ctx.ret, ctx.blocked); `callsite(site_va, {pre, post, prio})` one E8 call (ctx = registers, writable; `ctx.skip` in pre = don't call); `calls_to(target)` → sites; `remove(h)` | S2 ✅ (tests/lua/hooks.lua) |
| `mod.on_tick(fn)`, `mod.on_render(pre, post)`, `mod.on_present(fn)`, `mod.tick()` | after each sim_a (game tick) / around render / before Present; game ticks since armed | S2 ✅ |
| `mod.input` | `key(vk)`, `pressed(vk)` (this frame), `mouse()` {x,y,dx,dy,buttons,wheel}, `capture(bool)` (raw deltas), `pad()` (real mask), `mask()` (what the game got), `consume(bits)` / `inject(bits)` (next poll only), `PAD.{R,L,U,D,A,B,C,X,Y,S1..S5}` | S2 ✅ |
| `mod.lockstep` | `active()`, `frame()`, `hash()`, `dump(path)` (rml_loader.cfg `lockstep=1`; core/lockstep.h) | S2 ✅ |
| `mod.gfx` | `set_display{mode,w,h,scale,vsync,fps,aspect,hud_anchor}` (live apply via retail's Reset path), `refresh_rate()`, `on_device_reset` — S3 has the settings at boot (`rml_loader.cfg`, core/gfx.h) + read-only `mod.screen.info()` | S4–S5 |
| `mod.assets` | `replace(path, file)`, `transform(path_glob, fn(rgba,w,h,path))`, `reload(path)`, `extract(path)` (bytes from the user's archives), `setup` | S8–S9 |
| `mod.ui.native` | `page(menu, title, rows)`, `list`, `value_row`, `swatch`, `help_box(lines)`, `text`, `panel`; menus: `"title.options"`, `"pause.options"`, `"pause"` | S5 |
| `mod.ui` | ImGui dev panels (sotes API) — S3 ships the overlay itself (F10, the loader's own panel, `core/overlay.cpp`); mod panels later | S11 |
| `mod.game.title` | `codes()`, `cursor()`, `page()`, `unlock_mask()` (runs the scan), `rebuild()`, `picker()`, `CODE.*` | S2 ✅ |
| `mod.game.save` | `bank(i)` {occupied, gold, game_mode, day, clear_item}, `occupied()`, `checksum(i)` → stored, computed, `slot()`, `bank_va/work_va`, `finished()` (restamp: S11) | S2 ✅ |
| `mod.game.scene` | `id/name`, `dialog`, `mode`, `stage`, `stage_class`, `loading`, `paused`, `in_cinematic` | S2 ✅ |
| `mod.game.camera` | `eye/target/yaw/yaw_target/fov/near/far`, `mode` (incl. mod-added), `add_mode{name, on_enter, on_tick, on_leave, pose(eye,target)}`, `billboard_sync` | S6 |
| `mod.game.party` | Recette/partner/Tear pos, facing, octant, `hide_self` | S6–S7 |
| `mod.game.options` | music/se/voice/message speed/skip | S5 |
| `mod.game.draw2d/font` | quads in virtual 640×480 (anchor-aware), glyph text | S5 |
| `mod.game.{items,actors,customers,dialog,audio,shop,dungeon,guild,…}` | breadth | S11 |
