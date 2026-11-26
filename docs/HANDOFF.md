# HANDOFF — current checkpoint

Orient: this → [SESSIONS.md](SESSIONS.md) (pick the next session) → [DESIGN.md](DESIGN.md) →
[ENGINE-MAP.md](ENGINE-MAP.md). Engine facts live in `../openrecet` (record new ones there).

## Where we are (2026-11-26, S5 done)

- `nix develop --command make -C core` → `build/d3d8.dll` (C + C++: d3d8to9, ImGui; static libstdc++).
- Graphics: `backend=d3d9` (default) = game → d3d8_wrap (+ widescreen remap) → d3d8to9 → `d3d9_shim` → system d3d9;
  `backend=d3d8` = passthrough. Boot settings in `rml_loader.cfg` (`core/gfx.h`); **live** via `mod.gfx.apply`
  (retail's own Reset path; S5). F10 = dev overlay.
- Widescreen (`core/wide.h`): `aspect=fill|16:9|…`, HUD table `profiles/en-1.108/hud.txt`.
- Native UI (`core/lua/ui.lua`, `mod.ui.native`): pages in the title + pause Options; [M] `display` mod uses it.
- Mod API 1.4 (MOD-FORMAT.md ✅ rows). Tools: TESTING.md "Commands (S3/S4/S5)".
- Gates after touching graphics / UI: `rml test R tests/lua/{gfx,wide,hooks,ui}.lua` (ui.lua: `--mods ui_demo`, @fresh),
  `rml det market-buy-display --end-at 1640 --cfg-a width=640 height=480 --cfg-b width=854 height=480 aspect=fill`,
  `rml det title-options --mods display,ui_demo`, `rml det pause-options-saved --mods display,ui_demo`.
- Both repos local only — **no GitHub repo / push until the PoC mods work with showcase screenshots
  (owner 2026-11-26)**.

## Next: S6 — camera API + free camera

Per SESSIONS.md S6. Notes from S5:
- The free camera's help box: `mod.ui.native.help_box(x, y, lines)` (panel + glyphs); draw it from a render hook
  (inside retail's scene, after its 2D: e.g. a call-site post on the house render) — the kit's draw functions need
  retail's 2D state (they're the same 0x404efc / 0x47ca05 calls).
- Mod settings pages: `mod.ui.native.page("options", "Free Camera", rows)` with `choice` rows.
- FFI in mods: make ctypes once (`ffi.typeof`) — a declaration string per `ffi.cast` in a per-frame path fills LuaJIT's
  ctype table ("table overflow").
- Owner checks due: S4 + S5 sheets (`/mnt/ephemeral/recettear-mod-loader/s{4,5}-sheets/`), and the cutestation feel
  check: `tools/win_steam.py feel --cfg display=borderless scale=2 aspect=fill --secs 600` (+ the Display page:
  Options → Up → Right).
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
