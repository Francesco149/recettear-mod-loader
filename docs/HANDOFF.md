# HANDOFF — current checkpoint

Orient: this → [SESSIONS.md](SESSIONS.md) (pick the next session) → [DESIGN.md](DESIGN.md) →
[ENGINE-MAP.md](ENGINE-MAP.md). Engine facts live in `../openrecet` (record new ones there).

## Where we are (2026-11-26, S4 + S4.1 done)

- `nix develop --command make -C core` → `build/d3d8.dll` (C + C++: d3d8to9, ImGui; static libstdc++).
- Graphics: `backend=d3d9` (default) = game → d3d8_wrap (+ widescreen remap) → d3d8to9 → `d3d9_shim` → system d3d9;
  `backend=d3d8` = passthrough. Settings in `rml_loader.cfg`, documented in `core/gfx.h`: `display width height scale
  vsync refresh depth menubar overlay aspect hud fullbg clip2d chain chain9`. F10 = dev overlay.
- Widescreen (`core/wide.h`): `aspect=fill|16:9|21:9|…` — retail sees a 4:3 view, Hor+ 3D, 2D remapped, HUD table
  `profiles/en-1.108/hud.txt`. Asset layer seed `core/assets.h` (UI texture → path).
- Mod API 1.3 (MOD-FORMAT.md ✅ rows). Tools: TESTING.md "Commands (S3)" / "(S4)".
- Gates after touching graphics: `rml test R tests/lua/{gfx,wide,hooks}.lua`, `rml det market-buy-display --end-at
  1640 --cfg-a width=640 height=480 --cfg-b width=854 height=480 aspect=fill` (and `--cfg-a backend=d3d8 --cfg-b
  backend=d3d9`).
- Both repos local only — **no GitHub repo / push until the PoC mods work with showcase screenshots
  (owner 2026-11-26)**.

## Next: S5 — native UI kit + Display Settings

Per SESSIONS.md S5. Notes from S4:
- The display mod needs **live apply**: `g_gfx` + `wide_install()` run once at bring-up; S5 adds a re-apply path
  through retail's Reset (the shim already rebuilds from `g_gfx` on Reset; wide.c must recompute offsets, the RT
  texture is recreated by retail's own reload `0x47ae65`, the projection hooks read `g_gfx` per call).
- Native UI draws go through the same quad path: a mod page drawn at 640×480 virtual is centred like the game's
  (or anchor it with a table group).
- Owner checks due: the S4 sheets (`/mnt/ephemeral/recettear-mod-loader/s4-sheets/s4-*.png`), and a feel check on
  cutestation: `tools/win_steam.py feel --cfg display=borderless scale=2 aspect=fill --secs 600`
  (borderless 1080p 2×, widescreen, alt-tab, F10).
- unlock-menu decision taken (owner): menu unlocked regardless of saves (0.2, empty slot = fresh NG+ / Survival).
- S4.1 (owner feedback) landed: minimap whole, standees at the edges, title backdrop cover — SESSIONS "S4.1 result".
- S4.5: fix — Z rules only on the world map (`on:`); the menu hand was off its lists under cover. Backlog: SESSIONS "Widescreen backlog".
- S4.4: world map (bubble L; buttons + hand follow the cover zoom, action Z), pickup notice R (`@glyph`), shake fix.
- S4.3: enemy HP → right edge, chain counter → left edge, cover exceptions (`C` rules; pause art) — SESSIONS.
- S4.2: `fullbg=auto|pillar|cover|stretch` (zoom + crop = the interim until S9, which is now built LAST), table action
  X (procedural frame extension, the title frame). S5's display mod should offer `fullbg` as a widescreen mode.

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
