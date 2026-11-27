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
| `mod.input` | `key(vk)`, `pressed(vk)` (this frame), `mouse()` {x,y,dx,dy,buttons,wheel}, `capture(bool)` (raw deltas), `mouse_pending()` {dx, dy} (motion since this tick's latch — per-refresh cameras, 1.10), `pad()` (real mask), `mask()` (what the game got), `consume(bits)` / `inject(bits)` (next poll only), `block(vk, on)` (while the key is down, the bits retail's own bindings give it are cut at the same poll: API 1.7), `PAD.{R,L,U,D,A,B,C,X,Y,S1..S5}` | S2 ✅ |
| `mod.lockstep` | `active()`, `frame()`, `hash()`, `dump(path)` (rml_loader.cfg `lockstep=1`; core/lockstep.h) | S2 ✅ |
| `mod.gfx` | `apply{display, width, height, scale, aspect, vsync, refresh, fullbg, hud}` → ok, `"live"` \| `"reset"` (strings as in rml_loader.cfg; width = height = 0 = the mode's default; device settings land through retail's own Reset a few frames later, d3d9 only — nil + reason on d3d8); `modes()` {w, h, hz}; `monitor()` {w, h, hz}; `wanted()` {display, width, height, aspect, fullbg, hud, pending} | S5 ✅ |
| `mod.gfx` (high refresh) | `interp()` {on, recording, census, fps (0 = 60 / −1 = auto / N), hz, frames, replays, presents, real_presents, late, draws, matched, lerped, snapped, conflicts, cmds, bytes, alpha, ms_replay, now, t_ms, tick_ms, notes}; `interp_set{fps = 0\|N\|"auto", census, maxd, twod, sync, margin}` (live, no Reset); `interp_replay(α [, shot [, which]])` (replay frame k at α and present it now; α < 0 = the target as is); `interp_view(fn)` (fn(alpha) → eye xyz, target xyz per replay; the camera binding owns it, 1.10); `interp_draws("cur"\|"prev")`, `interp_trace(n)` {t, alpha, frame} — tests / diagnostics. Above 60 Hz the loader presents replays of the recorded D3D9 frame with matched draws lerped (core/interp.h); `mod.on_present` stays once per game frame (not per replay) | S10 ✅ (tests/lua/interp.lua) |
| `mod.assets` | `slot(path)` (retail's texture slot {tex, w, h} holding that UI picture now, or nil), `path(tex)` | S5 ✅ |
| `mod.assets` | `recolor(id, rules_text)` → regions {{id, name}…}, image globs (or nil, err): a recolour set from rules (core/recolor.h grammar: colour seeds in LAB + per-image rects — never pixels); `recolor_set(id, {region = "#rrggbb" \| false})` (regions left out stay original; no region on ⇒ D3DX gets the original bytes); `reload(glob)` → slots reloaded (retail's own free 0x4718d2 + loader 0x47193c, same slot; main thread); `hash(path)` (FNV of the resident texture's texels — tests); `stats()` {textures, transforms, transform_ms}. The transform runs in C on the loading thread (Lua can't run there): a Lua `transform(fn)` is not offered | S8 ✅ (tests/lua/wardrobe.lua) |
| `mod.assets` | `replace(path, file)`, `extract(path)` (bytes from the user's archives), `setup` | S9 |
| `mod.ui.native` | `page(menu, title, rows)` — menu `"options"` (title + pause Options) \| `"title.options"` \| `"pause.options"`; rows: `choice{label, values, labels, get, set, wrap, help, enabled}`, `button{label, activate, help, center}`, or a raw `{label, value(), step(dir) → false = no change, activate(), help (string \| fn), enabled(), swatch() → argb (a colour box left of the value, 1.8), alt() (Button 3, 1.8)}`; the returned page's `draw(slide_x, base_y, row)` draws extra art beside the panel (1.8); the page grows a header row (Up from the first row; Left / Right switch pages); `state()`, `pages()`. Drawing (inside retail's scene only — e.g. a call-site post on a render function): `text(x, y, s, argb, scale, align 'l'\|'c'\|'r', op 'x2'\|'x1')`, `measure(s, scale)`, `quad(slot, x, y, w, h, l, t, r, b, argb)`, `fill`, `art(name, …)`, `panel`, `plate(cx, y, w, title)`, `help_box(x, y, lines)`, `swatch`, `se(id)`, `slot(path)` — virtual 640×480, retail's own 0x404efc / 0x47ca05 calls. Pause-menu entries: not built (S8 used an Options page) | S5 ✅ |
| `mod.ui` | ImGui dev panels (sotes API) — S3 ships the overlay itself (F10, the loader's own panel, `core/overlay.cpp`); mod panels later | S11 |
| `mod.game.title` | `codes()`, `cursor()`, `page()`, `unlock_mask()` (runs the scan), `rebuild()`, `picker()`, `CODE.*` | S2 ✅ |
| `mod.game.save` | `bank(i)` {occupied, gold, game_mode, day, clear_item}, `occupied()`, `checksum(i)` → stored, computed, `slot()`, `bank_va/work_va`, `finished()` (restamp: S11) | S2 ✅ |
| `mod.game.scene` | `id/name`, `dialog`, `mode`, `stage`, `stage_class`, `loading`, `paused`, `in_cinematic`; `submenu()` (cc04: 1 = a table's display menu), `free_roam()` (house, cc08 1 / 4, no display menu / dialog / cinematic) | S2, S7 ✅ |
| `mod.game.camera` | house camera: `eye() / target()` {x,y,z}, `yaw() / yaw_target() / fov() / distance() / height()`, `retail_mode()` (0 / 2, the save's dword), `mode()` (0 / 2 or the mod mode's name), `modes()`, `house()`, `active()` (a mod mode in charge of the free-roam camera now), `add_mode{name, on_enter, on_leave, on_tick(active) (each tick, before the sim), pose(p) → true (p.eye / p.target edited in place after retail's pose; p.yaw, p.R, p.H), draw() (house 2D pass)}` — mod modes follow retail's 2 in the Button-4 cycle, the dword stays 2; `set_mode(name \| nil)`; `set_yaw_offset(rad [, snap])` (steers retail's yaw target: movement follows, retail's value back on leave / in cinematics; snap = the yaw too, no step); `set_projection{hfov \| fov, near}` / `projection()` (the house 3D pass while the mode is active; nil = retail's); `add_mode{…, order}` (cycle position, default 100); a mode's `on_tick` runs before the yaw update; last mode in `rml_mods.cfg` `rml.camera_mode`, restored at the first house tick; modes may add `late(p)` → true (1.10): called per display refresh above 60 Hz with p.eye / p.target = the mode's pose lerped between the last two frames at p.alpha and p.yaw = the frame's yaw; the loader builds the view as retail does (0x40120c's D3DX calls on its own buffers) and puts it on every draw that used the house view — mouse look at the display rate, render-only. | S6, S7, S10.1 ✅ |
| `mod.game.party` | `pos(slot)` (0 Recette, 1 adventurer, 2 Tear), `facing()` / `set_facing(rad)` (walks along (sin f, cos f); the camera's forward = facing −yaw), `octant()`, `sprite_top(slot)` (world units), `hide_self(on)` / `hidden()` (her billboard + shadow, render only) | S7 ✅ |
| `mod.game.options` | `get(k)` / `all()` / `max(k)`: music / sound / voice (0..9), message_speed (0..2), skip_unread (0..1) — retail's save-header fields | S5 ✅ |
| `mod.game.draw2d/font` | → `mod.ui.native.quad / text / measure` (one drawing module) | S5 ✅ |
| `mod.game.{items,actors,customers,dialog,audio,shop,dungeon,guild,…}` | breadth | S11 |

**LuaJIT FFI in mods:** create ctypes once (`local T = ffi.typeof('void (__cdecl *)(int)')`, then `ffi.cast(T, va)`);
a declaration string per `ffi.cast` mints a new ctype each call and, in a per-frame path, fills LuaJIT's ctype table
("table overflow") within a minute.
