# Recettear Mod Loader — design

**North star (inherited from `../sotes-mod-loader`): a bad mod can't crash the game, two mods can't
clobber each other, and a cosmetic mod can't change the game.** The third clause is new here: Recettear's
logic is a fixed 60 Hz simulation, so "render-only" is a property we can *prove* (lockstep replay, mod on
vs off, identical state — see TESTING.md), not just claim.

A native loader for the retail Recettear exe (Steam `recettear.exe`, SteamStub-wrapped, or the Steamless
`recettear.unpacked.exe` — same code once decrypted). It hosts a **LuaJIT** mod API plus **native DLL
mods** through the same registries, owns the **graphics device** (so graphics QoL is a first-class loader
service, not a hack), and gives mods a **native-looking UI kit** built from the game's own font and panels.

Engine facts and every VA below: [ENGINE-MAP.md](ENGINE-MAP.md). Canonical RE home: `../openrecet`
(record new engine findings THERE — `docs/findings/`, `engine-quirks.md` — and only pointers here).

## Enforced invariants

1–7 are sotes-mod-loader's, unchanged (its `docs/DESIGN.md` "Enforced invariants"): no engine calls off
the main thread; don't hook boot/teardown; expose scene-state signals so mods self-gate; every memory
access guarded; crash-resilient log; single instance + clean unload; every mod callback inside an SEH /
`pcall` boundary. Added:

8. **Saves stay vanilla.** No mod writes a value into a save bank that retail can't produce (e.g. the
   camera-mode dword stays 0/2; extra camera modes live in loader state). Mod state persists in
   `rml_mods.cfg` / `mod_data\`, never in `save.dat`. Gate: a save written with every mod on loads in the
   vanilla game.
9. **Never ship game assets.** Anything derived from the game's files (HD textures, recolour masks,
   extracted sprites) is generated on the user's machine from their own copy (first-run setup, consent
   prompt — sotes api 1.11 pattern). Mods ship *rules and code*, not pixels.
10. **Render-only mods are proven render-only.** A mod declares `render_only = true` in `mod.toml`; the
    lockstep gate replays a movie with and without it and requires identical sim state + `save.dat`.
11. **Fixed VAs, verified code.** The exe has no relocations (ImageBase 0x400000); every symbol carries a
    code hash checked at bootstrap. A mismatch disables that symbol (and the bindings / mods using it),
    never the whole loader.

## Architecture (bottom → top)

```
 d3d8.dll proxy  ── the game's own static import (no exe edits, no injector)
   ├─ Bootstrap        ── DllMain: nothing but logging (SteamStub hasn't decrypted .text yet);
   │                      first Direct3DCreate8 (main thread, post-decrypt, window exists) = bring-up
   ├─ Edition check    ── .text code hashes → edition id (steam-en-1.108; unpacked = same)
   ├─ Graphics layer   ── D3D8 API in, D3D9(Ex) out (vendored d3d8to9, BSD-2) or D3D8 passthrough;
   │                      present params / display mode / render scale / pacing / depth format
   ├─ Memory service   ── guarded r/w, typed views, AOB scan        (sotes core, reused)
   ├─ Hook registry    ── MinHook, one trampoline per VA → ordered per-mod chain;
   │                      Tier-1 observers / Tier-2 typed (FFI)      (sotes core, reused)
   │                      + call-site redirection (E8 rewrite) where a function-start hook is unsafe
   ├─ Executor         ── engine-thread callbacks: on_frame (render) / on_tick (sim 60 Hz) /
   │                      on_render (pre/post) / on_present; mod.main queue (sotes core, reused)
   ├─ Input layer      ── WndProc subclass (mouse, raw keys: the game has no mouse at all)
   │                      + pad-mask filter after the game's poll (mods consume / inject buttons)
   ├─ Asset layer      ── texture load hook keyed by game path: replace (HD), transform (recolour),
   │                      reload-by-name; virtual file overlay onto mod_data\ (never the game dir)
   ├─ Game bindings    ── mod.game.* : title, options, save, party, actors, camera, shop, items,
   │                      dungeon, scene, dialog, audio … each togglable, each with its evidence
   ├─ UI kit           ── (a) native: game font + panels + list widget, pages injected into the
   │                      game's own Options / pause menus   (b) ImGui dev overlay (DX9 backend)
   ├─ Native bridge    ── stable C ABI `RmlModInit(const RmlApi*)`       (sotes pattern)
   └─ Lua runtime      ── LuaJIT, JIT off, FFI on; mods\<id>\init.lua    (sotes core, reused)
```

### Why `d3d8.dll`, and why bootstrap at `Direct3DCreate8`

- The game imports `KERNEL32 USER32 GDI32 SHELL32 ole32 WINMM DINPUT8 d3d8 d3dxof ADVAPI32` — no
  `version.dll` (sotes' proxy). `d3d8.dll` is a direct import of both the Steam and unpacked exes, and it is
  the DLL we must own anyway for graphics.
- The Steam exe's entry is in SteamStub's `.bind` section; imports resolve *before* the stub decrypts
  `.text`. DllMain therefore must not hash or hook code. `Direct3DCreate8` is called exactly once, from
  the device-creation function `0x47ac6a`, on the main thread, after the ini is read and the window exists,
  before any texture or frame — the ideal bring-up point (no SteamStub race, unlike sotes' 40–50 ms one).
- Things retail decides *before* `Direct3DCreate8` (the ini read `0x47a474`, the window `0x47aa8b`,
  the projection seed `0x451790`) are overridden at bring-up by rewriting the globals they produced
  (back-buffer size `0x5cbc04/08`, window style/size) before `CreateDevice` reads them.
- Users can chain another `d3d8.dll` (DXVK, ReShade's d3d8to9) via `rml_loader.cfg` `chain=`.

### Graphics layer — D3D9 by default (S3)

**As built (S3):** `game (D3D8) → d3d8_wrap (factory/device: mods, shots) → d3d8to9 (vendored,
core/d3d8to9/PATCHES.md) → d3d9_shim (C, generated forwarders) → system d3d9 / chain9=`. The shim owns
presentation: the real swap chain is the **output** (window client / mode); the game draws into the shim's own
render target of the **game size** (4:3 picture × render scale) + a D24S8 depth surface — `GetBackBuffer` hands
the game that target, and retail always reaches its back buffer through GetBackBuffer / GetRenderTarget, so no
other call needs rewriting. Present: bilinear halving steps → `StretchRect` into the pillar/letterboxed rect →
ImGui overlay at native resolution → Present. Retail sizes everything from `0x5cbc04/08` (2D scale, RT texture),
so arbitrary game sizes just work (2880×2160 tested). Settings: `rml_loader.cfg`, documented in `core/gfx.h`.
**Plain D3D9, not D3D9Ex**: Ex forbids `D3DPOOL_MANAGED`, which D3DX8 uses for every texture (FLIPEX would need
a managed-pool emulation; revisit with S10's pacing work). Gate: `rml det … --cfg-a backend=d3d8 --cfg-b
backend=d3d9` = 0 state diffs (the SkinnedMesh objects' `D3DCAPS8` copies are environment:
`tests/lockstep/env-d3d.txt`).

Original plan (S0):

The game is fixed-function D3D8 plus a statically linked D3DX8 (all calls go through our wrapped device).
Translating to D3D9 in-process (crosire's d3d8to9, vendored, BSD-2) buys: the official ImGui DX9 backend,
`D3DSWAPEFFECT_FLIPEX` / present-interval control on Windows, `D3DFMT_D24S8` depth (retail asks for
D16 — too coarse for a first-person near plane), MSAA, `StretchRect` for render scale, and DXVK's mature
d3d9 path on Linux. `backend=d3d8` keeps a thin passthrough (the openrecet trace-studio proxy is the
skeleton: `tools/trace_studio_v3/proxy/`) for A/B and fallback.

Services (settings in the `display` mod; mechanism in the loader):

| setting | mechanism |
|---|---|
| Resolution | back buffer = window client × render scale; engine 2D already scales by `w/640` |
| Display mode | windowed (menu bar stripped) / borderless (WS_POPUP on the monitor) / exclusive |
| VSYNC | present interval (fullscreen retail forces ONE; windowed retail = immediate) |
| Frame rate | `fps` = 60 (retail) / auto / N: above 60, replays of the recorded frame with matched draws interpolated (S10, below) |
| Render scale | render at k× then filtered downsample at present (SSAA); also the 640×480-only RTs |
| Aspect | Hor+ (S4, `core/wide.h`): retail keeps a 4:3 view (`0x5cbc04` = view_w); the render target is wider; the 18 PerspectiveFovRH call sites get the real aspect; 2D remapped in the D3D8 wrapper |
| HUD anchor | the 2D remap: centre the 4:3 view (+ clip to it), stretch fills, pillarbox full-screen pictures, push HUD widgets (key atlas quads, `profiles/en-1.108/hud.txt`) toward the edges by `hud=%` |
| HD textures | asset layer replacement, logical size kept (UVs divide by slot w/h) |
| Depth | D24S8 instead of D16 |
| Device reset | retail's own reset path (`TestCooperativeLevel` → `0x474e7a` → `Reset` → reload); we patch the cached present params `0x73de268` |
| Live change (S5) | `mod.gfx.apply` stores the request + makes the device lost; the D3D8 Reset wrapper applies it (geometry, window, `0x5cbc04/08`, widescreen) before retail's Reset; retail's reload rebuilds its RTs at the new size |

**Widescreen (S4, `core/wide.h`).** Retail's logic, layout and RT math keep seeing a 4:3 back buffer of `view_w ×
game_h` (a size class it already supports); only the real render target is `game_w` wide. Three hooks make the picture
wide: the projection aspect at the 18 `0x4a3ee8` call sites (Hor+: same vertical FOV), the scene RT texture created at
the real size (CreateTexture), and a copy-and-remap of every pre-transformed (XYZRHW) `DrawPrimitiveUP` into a
game-sized target, per quad: full-width fills (no texture / RT / tiny or a few atlas texels stretched) → stretched;
full-screen pictures → `fullbg=auto` (default: the table's per-picture `S` stretch / `F` cover / `X` extend, else
centred with black margins) | `pillar` | `cover` (zoom + crop) | `stretch`; HUD widgets matched by
the anchor table → pushed toward the edge (`hud=` %); everything else → centred and clipped to the 4:3 column (no
off-screen layout leaks into the margins; `clip2d=0` off). 3D→2D markers (`0x490d29`) are widened so they stay on
their actor. The 2D vertex copy is ours; what does change in game memory is render state (the projection matrices,
the marker outputs) — `rml det` across aspects is the render-only proof (TESTING "Commands (S4)").

**> 60 FPS (S10, `core/interp.h`).** The sim is locked at 60 Hz (`0x47be92`: N sims then one render), and retail's
render mutates game state (the ESC-prompt phase `0x6a4999c`, frame / fps counters, the glyph cache — openrecet
`winmain-and-bootstrap.md` "Presentation between ticks"), so a second retail render per tick is not render-only.
Instead the d3d9 shim **records** every state / draw call of each real frame (generated thunks → `irec_call`: args +
DrawPrimitiveUP data copied, COM args AddRef'd, a shadow of the device state gives each frame its start state), keeps
frames k-1 and k, **matches** k's draws to k-1's (signature = primitive, counts, stride / FVF, stage-0 texture, VB /
IB, render target; nearest anchor among equals: UP centroid × WORLD or the WORLD translation; camera cuts and moves
beyond `interp_maxd` snap) and, per display refresh, **replays** frame k into the game target at α = (now − T_k) /
tick (T_k = retail's nominal tick time; S10.2: sampled on the vblank grid, shown moment = grid − tick − 4 ms over the
pairs k-1 → k / k-2 → k-1 so late ticks never hold the picture): WORLD / VIEW / PROJECTION and UP world positions of matched draws lerped,
pre-transformed 2D and unmatched draws as recorded (UVs / animation frames always k's). The picture runs one tick
behind the sim. The pump runs at the clock call site (pre) and in the tick's Sleep `0x47bfa7` (redirected); vsync
paces it, else a fixed cadence. Nothing in game memory is touched: render-only by construction (`rml det` with
recording on = identical). A resource written while a frame holds it marks that frame unreplayable (shown as is).
`fps = 60` (default) = retail; `auto` = the monitor's refresh when > 60.

### Hooks

Reuse sotes' registry as-is (MinHook trampolines, chained per VA, Tier-1 observer / Tier-2 typed via
LuaJIT FFI closures behind a main-thread gate). Recettear-specific: **call-site redirection** (rhost's
technique: rewrite one `E8 rel32`) for the many engine functions with exactly one caller — it hooks *one
use* of a function without touching the function (e.g. the projection build only in the house render
pass, `0x45bbf9`, not all 19 sites).

### Executor callbacks

| callback | where | rate |
|---|---|---|
| mod init (`init.lua`, `RmlModInit`) | the game's `CreateDevice` returning (main thread; window + device up, before the boot scene builds the title rows) | once |
| `mod.on_frame` / `mod.on_render(pre, post)` | render `0x4547ab`'s one call site (`0x47bf50`), pre / post | one per rendered frame (60 Hz; none while paused) |
| `mod.on_tick` | sim_a `0x4536cb`'s one call site (`0x47bf25`), post | one per game tick (60 Hz, ×(speed+1)) |
| `mod.on_present` | our Present wrapper | per game frame (replays between ticks don't call it) |
| `mod.main(fn)` | next `on_frame` | queue |

All engine hooks of the loader itself are **call-site redirects** (`core/callsite.h`): the loop's single
calls to the clock, the poll, sim_a and render are rewritten to per-site thunks (pre / post / skip); the
functions' own bytes stay untouched, so mods can still MinHook their entries (both coexist — tested).

`on_tick` is the only place a mod may change sim state; render-only mods use `on_render` / camera
overrides and are held to invariant 10.

### Lockstep (S2, `core/lockstep.h`)

`lockstep=1` makes a run a pure function of (save, movie, seed) — openrecet's rhost recipe inside the game
process: virtual clock on the clock's call site (one sim + one render per loop tick), deferred loader workers,
virtualized time imports, seeded RNG, movie masks instead of the poll (openrecet's flat-trace format, so its
scenarios replay here). Proven: same RNG trajectory as rhost on `market-buy-display`. `rml det` builds
invariant 10 on it.

### Input layer

Retail input = DirectInput8 keyboard + up to 4 pads, polled by `0x47b73c` into a 14-bit pad mask
(`0x73dddd0`, edges `0x73dddd4`). No mouse. The loader:
- subclasses the WndProc (`0x47b2e7`) for mouse (move, buttons, wheel, raw input when captured) and
  keys the game ignores (PgUp/PgDn, Home/End, [ ], Tab, Backspace…);
- runs a **pad-mask filter** after the poll: mods read the real mask, may *consume* bits (free camera eats
  Skill 1–4 while active) or *inject* bits (first person maps WASD/click to directions/confirm);
- exposes `mod.input.{key, mouse, capture, pad, consume, inject}`. Injection is per tick so lockstep
  replays stay deterministic.

### Asset layer

All game textures pass through two loaders keyed by path (`0x47193c` UI/sprites, `0x471b24` meshes; both
call D3DX `0x4cd30e` with the still-encoded file bytes). The loader hooks them and offers, per path:
- **replace**: a file under `mod_data\<mod>\…` (PNG/DDS/TGA, any size); the slot keeps the *logical* w/h
  (`slot[1]/[2]`) so UVs stay right — D3DX is told the real size, the game the logical one;
- **transform**: a callback gets decoded RGBA + path, returns pixels (recolour);
- **reload(path)**: re-run the game's own loader for the slot holding that path (live recolour).
Loose files in the game dir already override the archives; the loader never writes there.

### Game bindings — `mod.game.*`

Generated + hand-written from openrecet's knowledge (`tools/drive/vars.json` = 300+ named, probe-validated
retail globals; `docs/port-ledger.json` names; findings). Each module togglable (sotes pattern), each field
annotated with its evidence (probe / port-verified / unverified). First modules (the PoC mods' needs):
`title` (menu codes, unlock mask, picker), `save` (header, banks, checksum restamp), `options`, `scene`,
`party`, `camera`, `input`, `shop`, `dungeon`, `textures`, `draw2d`, `font`. Later: `items` (item table),
`actors`, `customers`/haggle, `dialog`/event scripts, `audio`, `guild`, `encyclopedia`, `news`.

### UI kit

- **Native (default for players):** `mod.ui.native` — panels, lists, value rows (`< value >`), colour
  swatches, help boxes — drawn with the game's 2D quad path (`0x404efc` family) and glyph atlas, so a mod
  page looks like the game's (reference screenshots: the Display Settings page, the Wardrobe). Pages plug
  into the game's own menus: a page set on the **title Options** submenu and the **pause Options** page
  (left/right switches pages), and new **pause-menu entries**.
- **As built (S5, `core/lua/ui.lua`):** one shared instance; hosts = retail's two Options pages (title logic `0x49a59e`,
  pause options logic `0x47fc44`, both drawn by the shared panel render `0x49c050`). With a mod page registered the
  Options page grows a **header row** (the item_win arrow plate over the panel top): Up from the first row reaches it,
  Left / Right switch pages (retail's page first). A mod page replaces the `0x49c050` call (6 rows of retail's pitch,
  scrolling, values right-aligned, help line) and its host logic sees only Button 2 (retail closes Options as
  usual); the pad words are put back right after the host's logic call. Retail's hand and SEs. `rml det` with mod
  pages on stays identical (the 2D quad array is render scratch: `tests/lockstep/env-draw.txt`).
- **Dev overlay:** ImGui (DX9 backend) on F10, fed by sotes' lock-free snapshot pipeline. Debug tools,
  binding dashboard, live symbol/memory views. Not required by player-facing mods.

## Locked decisions (S0)

- Repos: `recettear-mod-loader` (loader + launcher + docs) and `recettear-mods` (mods + registry +
  showcase + asset pipelines). Names: Lua `mod.*`; DLL `d3d8.dll`; log `rml.log`; cfg `rml_loader.cfg`,
  `rml_mods.cfg`; native ABI `RmlModInit(const RmlApi*)`.
- Core forked from `sotes-mod-loader` at a pinned commit (provenance in `core/UPSTREAM.md`); game-agnostic
  fixes flow both ways by hand. Extracting a shared core library is deferred until both loaders are stable.
- LuaJIT, JIT compiled out, FFI on (sotes decision, same reasons).
- Graphics: D3D9(Ex) translation default, D3D8 passthrough fallback, optional chain.
- Build: own `flake.nix` (i686 mingw, LuaJIT, ImGui, MinHook, d3d8to9 sources), self-contained.

## Open decisions (owner)

- **NG+ / Survival without a cleared save** (unlock-menu): retail's picker for codes 4/6 lists only banks
  with GAME_MODE 3 + the clear item. Options: (a) list every occupied bank (NG+ from any save carries that
  save over); (b) also allow a fresh start (no source bank) with retail's defaults; (c) both, (a) default.
- **Free camera / first person outside the shop**: retail's camera cycle exists only in house stages
  (scene type 0–4). Extending it to the dungeon/town needs RE (button D's role there). Proposed: shop
  first, dungeon in a follow-up.
- ~~Publishing~~ **decided 2026-11-26:** both repos stay local until the PoC mods work and the showcase
  screenshots exist (S12); only then create the GitHub repos and push.
