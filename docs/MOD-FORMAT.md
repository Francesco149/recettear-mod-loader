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
api          = "0.1"
min_version  = "0.1.0"

[config.fov]               # schema → mod.config + the launcher + native options pages
type = "float"  default = 100.0  min = 70.0  max = 130.0
label = "Field of view"
```

`requires` (other mods + versions) and `setup` (first-run asset generation, consent) as in sotes 1.11.

## API surface (planned; S = session that lands it)

| namespace | contents | S |
|---|---|---|
| `mod.log/name/dir/config` | logging, identity, settings | S1 |
| `mod.edition` | `recettear_steam_en_1108` | S1 |
| `mod.mem` | guarded `u8..f64/bytes/cstr/ptr` r/w, `scan`, `alloc` | S2 |
| `mod.sym` | `va(name)`, `info`, `find`, `name_at` (hash-verified) | S2 |
| `mod.hook` | `entry(va, fn)` (Tier-1), `typed(va, "sig", {pre, post, replace})` (Tier-2), `callsite(site_va, fn)` | S2 |
| `mod.on_frame/on_tick/on_render/on_present`, `mod.main` | executor | S2 |
| `mod.input` | `key(vk)`, `mouse()` {x,y,dx,dy,buttons,wheel}, `capture(bool)`, `pad()` (real mask), `consume(bits)`, `inject(bits)`, `PAD.*` names | S2 |
| `mod.gfx` | `display()` / `set_display{mode,w,h,scale,vsync,fps,aspect,hud_anchor}`, `refresh_rate()`, `on_device_reset` | S3–S4 |
| `mod.assets` | `replace(path, file)`, `transform(path_glob, fn(rgba,w,h,path))`, `reload(path)`, `extract(path)` (bytes from the user's archives), `setup` | S8–S9 |
| `mod.ui.native` | `page(menu, title, rows)`, `list`, `value_row`, `swatch`, `help_box(lines)`, `text`, `panel`; menus: `"title.options"`, `"pause.options"`, `"pause"` | S5 |
| `mod.ui` | ImGui dev panels (sotes API) | S3 |
| `mod.game.title` | `codes()`, `unlock_mask`, `set_unlock(mask)`, `picker_filter(fn)` | S2 |
| `mod.game.save` | `header`, `bank(i)` views, `restamp(i)`, `active_slot` | S2 |
| `mod.game.scene` | scene id, stage, stage class/type, `dialog`, `paused`, `loading`, `in_cinematic` | S2 |
| `mod.game.camera` | `eye/target/yaw/yaw_target/fov/near/far`, `mode` (incl. mod-added), `add_mode{name, on_enter, on_tick, on_leave, pose(eye,target)}`, `billboard_sync` | S6 |
| `mod.game.party` | Recette/partner/Tear pos, facing, octant, `hide_self` | S6–S7 |
| `mod.game.options` | music/se/voice/message speed/skip | S5 |
| `mod.game.draw2d/font` | quads in virtual 640×480 (anchor-aware), glyph text | S5 |
| `mod.game.{items,actors,customers,dialog,audio,shop,dungeon,guild,…}` | breadth | S11 |
