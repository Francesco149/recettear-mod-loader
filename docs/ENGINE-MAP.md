# Engine map — what the loader and the PoC mods stand on

Retail `recettear.unpacked.exe` (sha256 `ab7d1d95…7c27d`), "RECETTEAR Ver 1.108", ImageBase 0x400000,
**no relocations** (every VA fixed). The Steam `recettear.exe` is the same code under SteamStub (entry in
`.bind`). Source of every fact: `../openrecet` (paths below are relative to it). IDA export:
`/mnt/ephemeral/openrecet/decompiled-ida/all_ida.c` (line numbers `IDA n`). **openrecet is the canonical
RE home** — new engine facts go there; this file keeps pointers + what the loader needs.

Evidence tags: **[probe]** retail-observed (rd/rhost probe), **[port]** ported + verified, **[doc]** read
from decompile/docs only, **[?]** unknown / to RE.

## Boot, window, device

| what | VA / global | notes |
|---|---|---|
| WinMain | `0x47bfb3` | `docs/findings/winmain-and-bootstrap.md` [doc] |
| WndProc | `0x47b2e7` | menu IDs `0x9C45..49` resize 0.5×..3×; `0x9C44` aspect lock; `WM_ACTIVATE` pauses `0x73dfca0` + (un)acquires DInput; ESC → `0x452911` |
| ini read | `0x47a474` | `recet.ini [setup]`: `winmode 0x438b164`, `screen` → `0x5cbc04/08` (0 640×480, 1 800×600, 2 1024×768, else 1280×960), `fps 0x438ccdc`, `aspect 0x438cce4` (window 4:3 lock only), `dispfps 0x438cce0`, `sfnouse 0x438b1b0`; others [?] (`docs/formats/recet-ini.md`) |
| window | `0x47aa8b` | class "Azumanga Main Window", `WS_OVERLAPPEDWINDOW`, menu 0xB7 when windowed; hwnd `0x73dfc7c` |
| device | `0x47ac6a` | `Direct3DCreate8(220)`; IDirect3D8 `0x73dfcb8`, device `0x73dfcbc`; present params cached at `0x73de268` (reused by Reset); D16 auto-depth; windowed = DISCARD + interval default, fullscreen = COPY + INTERVAL_ONE; flags 0x44 → 0x80 → 0x20 |
| DInput | `0x47af52` | keyboard + ≤4 pads, buffered 100, FOREGROUND\|NONEXCLUSIVE |
| render targets | `0x47ae65` | back-buffer-sized RT tex `0x73de648` (surf `0x73de630`); fixed 1280×256 blur RT `0x73de64c`/`0x73de634`. Any 4:3 `0x5cbc04/08` (up to 2880×2160 tested) scales the whole frame [probe, S3] |
| device lost | render fn | Present → DEVICELOST sets `0x5c5958 = 0`; `TestCooperativeLevel` → `0x474e7a` (free 30 slots + RTs) → `Reset(0x73de268)` → reload `0x472f5d` + per-scene switch. Verified end to end through the d3d9 shim (`tests/lua/gfx.lua`) [probe, S3] |
| back buffer | — | retail only reaches it via `GetBackBuffer` / `GetRenderTarget` → the shim's game target [probe, S3] |
| D3D environment | `0x73cba20`×4, `0x73da2f0`×20 (stride 0x2f0) | SkinnedMesh objects: `IDirect3D8*` +0x108, `D3DCAPS8` copy after it — differs per D3D implementation, masked by `tests/lockstep/env-d3d.txt` [probe, S3] |

## Main loop / timing

- Loop: PeekMessage idle → tick `0x47be92` (when not paused) / WaitMessage. [doc] The tick is **not** one call
  per frame: it busy-spins (no `Sleep`) in the last ~3.3 ms of each 16.67 ms budget — ~43k calls/s measured
  under wine (S1, `rml`). Per-frame work hooks render `0x4547ab` (single caller = the tick) instead. [probe]
- Tick: clock `0x47be2f` (QPC ms, `timeGetTime` fallback); frame table `0x5cbc58` = {50,100,150,250,500}
  thirds-of-ms (60/30/20/12/6 FPS); input poll `0x47b73c` when Δ ≥ 16.67 ms; under budget → `Sleep`;
  else `sim_a 0x4536cb` + `sim_b 0x49966a` × (speed+1), then render `0x4547ab` once. [doc, rhost-proven
  single call sites: `docs/findings/in-process-retail-host.md`]
- Logic fixed at 60 Hz; no interpolation (the loader adds it at the D3D level, S10). Render `0x4547ab` mutates state
  (ESC-prompt phase `0x6a4999c`, counters, glyph cache): never call it twice per tick. Nominal tick time at render =
  `0x73de61c` − `0x73de624`/3 ms; the tick's only Sleep = `call [0x515058]` at `0x47bfa7` (S10 redirects it). Present: inside `0x4547ab` (`EndScene` → `Present(0,0,0,0)`,
  IDA 55446).
- Asset loads run on `CreateThread` workers (engine-quirks §119) → texture hooks may fire off-thread.

- Call sites the loader redirects (all single, `rml` logs them): clock `0x47be9e`, poll `0x47becd`, sim_a
  `0x47bf25`, render `0x47bf50`. The held mask `0x73dddd0` is OR-filled by the poll and cleared after each
  render; sim_a derives pressed `0x73dddd4` / repeat `0x73dddd6` from it (openrecet engine-quirks §89) — so a
  filter on the poll's post is complete. [probe]
- Boot order: CreateDevice → the boot scene builds the title rows → loop tick 1. Mods init at CreateDevice. [probe]

## Projection / 2D

Full write-up: `../openrecet/docs/findings/widescreen-2d-and-projection.md` (S4).

- Projection: `D3DXMatrixPerspectiveFovRH 0x4a3ee8`, 18 direct callers, all pass aspect 4/3 (hooked per call site
  by `core/wide.c` for Hor+) [probe]; near 1.0; far 2000/350/50/500/50000/59000 per pass. Matrix `0x73de2dc`.
  Per-site FOV table [?].
- 3D→2D markers: `0x490d29` (sole caller `0x490c78`, 10 callers) projects to the 640×480 virtual screen with scales
  `0x95d37c8/cc` from the projection — damage numbers, bubbles. [doc + probe]
- No `SetViewport` calls (device default viewport) [doc].
- 2D: pre-transformed FVF `0x1c4` quads into `0x605208` (count `0x647e0c`) via `0x404efc` (mirror `0x404e61`,
  unscaled `0x404e98`), flushed by `0x405354` = `DrawPrimitiveUP(TRIANGLELIST)` — **every** 2D draw seen in S4's
  scenarios [probe]. Virtual 640-wide space; x **and** y scaled by `0x5cbc04/640` (assumes 4:3). Shake
  `0x438cc18/1c`. Glyph text: one SetTexture + quad + flush per glyph (`0x47ca05`, generated textures).
  `0x5cbc04/08` readers: the finding's list (14 functions).
- HUD widgets are atlas plates: `bmp/item_win.tga` (money / day dial, merchant level, floor name), `hpmp_base.tga` /
  `hpmp_exp.tga` (party), `data_win.tga` (button hints) — table `profiles/en-1.108/hud.txt`. Minimap `0x407cac`:
  `map.bmp` only, right-anchored by retail (origin x = 620 − 16·W, y = 432 − 16·H; grows leftward). Enemy HP: `ene_hp2.tga` plate (360,0)–(640,64)
  top-right + `bmp/en/*_mini.tga` + `hpmp_base` digits. Chain counter (`0x407cac`, `0x438b90c > 0`): `item_win`
  digits from x 16 + label (96,160)–(192,200). Event standees
  `bmp/ivent/NNname_NN.tga` (512 px, hang off the 4:3 column). Title backdrop `title_bg2.bmp` = 640×840 in a 1024²
  texture, a 640×480 window scrolled down by the title render `0x49c644` (no columns past 640).
  Full-screen fades = `bmp/system.bmp` pieces stretched; pictures = one quad over (0,0)–(640,480). [probe]
- Scene RT `0x73de648`/`0x73de630` at `0x5cbc04/08` (transitions, radial blur, pause background, composited by
  `0x454191` with full-screen quads); blur RT fixed 1280×256 [doc + probe].

## Options pages (S5 — native UI hosts)

Full write-up: `../openrecet/docs/findings/options-page-hosts.md`.
- Shared panel render `0x49c050(slide_x, base_y, row, saving)` (callers `0x48150c` pause, `0x49c644` title); row −1 =
  none lit. Title host = logic `0x49a59e` (sub-page `0x9643524` == 2, ramp `0x9643520`, cursor `0x9643530`); pause host
  = `0x47fc44` from `0x47fa76` (cursor `[0x74b2834 + 4·0x74b288c]`, slide `0x74b2880`). Hand `0x435710` at
  (168, 168+40·row). [doc + probe]
- Glyphs `0x47ca05 / 0x47d14c / 0x47d2db (x, y, s, argb, scale)`, measure `0x47d0ea`; quads `0x404efc` + `0x405354`. [doc]

## Textures

- UI/sprite loader `0x47193c(colorkey, slot, path, w, h)` (22 callers): loose file first (`fopen`), then
  archives (`0x4346bf`: bmpdata.bin, then lnkdatas.bin); D3DX `0x4cd30e`
  (`CreateTextureFromFileInMemoryEx`, Width/Height = expected w/h, 1 mip, MANAGED); key 0xFF00FF00 for
  `.b*`. Writes w/h to `slot[1]/[2]` (UVs divide by these). `docs/findings/texture-loader.md`.
- Mesh loader `0x471b24(slot, path)` (from `0x472836`): mips 0, forced green key, `.tga→.bmp` swap,
  downscale by `0x5c7e0c[0x438b184]`.
- Glyph atlas `0x47cf22` (generated pixels, slots `0x73dfb44+4i`) — no file.
- Archives: `lnkdatas.bin` (140-B entries) → `bin/data###.bin` (LZSS stream, 10 MiB chunks); `bmpdata.bin`
  (96-B entries, LZW) read first. Formats `docs/formats/data-bin.md`, `bmpdata.md`; extractor
  `tools/extract/data-bin.py`.

## Recette's images (wardrobe targets) — all truecolour, no palette

| image | format | use |
|---|---|---|
| `bmp/chr/chr00.bmp` | 24-bit BMP 512×1024, green key; ~90-colour pixel art | field sprite sheet; desc `idx/recette.idx`, cells `bmp/chr/formdata.bin`; slot `0x73a9b18[char*0x10]` = {tex, 512, 1024, group 1}, loaded at boot by `0x472f5d` (resident: the wardrobe reloads it live). A front figure = head strip (128,32)-(192,64) over body strip (128,0)-(192,32) |
| `bmp/ivent/01recette_00..07.tga` | 32-bit TGA 512×512 (type 2, bottom-up) | dialogue standees, one pose (only the face changes); event loader `0x46bf38` (group 8, per event) |
| `bmp/ivent/dot_recet01..03.tga` | 32-bit TGA 128×128 | the kneeling chibi with the shop sign (one pose) |
| `bmp/pause_bg_rete.tga` | 32-bit TGA 1024×512 | the pause menu's art: Tear (left, x < 305) + Recette |
| `bmp/ivent/bg_recettear.bmp` | 24-bit BMP 640×480 | Recette + Tear over the painted town — not recoloured (background shares her colours) |
| `end_ss01..13.tga`, `hpmp_base.tga` face icons | TGA | ending screenshots / HUD faces — not covered |

Field draw: walker `0x4552d0` sets the sheet (`0x45649f`), leaf `0x45a56f` builds billboards, colour
0xff808080, POINT filter. Shadows `0x45aa36`/`0x46f648`.

## Texture slots + reload (asset layer, S8)

- `0x47193c(group, slot, path, w, h)`: slot = {tex, w, h, group}; registers the slot in the 200-entry table `0x73a97e8`
  (`0x47183b`; full ⇒ MessageBox). Free one texture: `0x4718d2(tex)` (release + clear its slot + unregister); free a
  group: `0x471905(group)`. Reload = `0x4718d2(slot[0])` then `0x47193c(slot[3], slot, path, slot[1], slot[2])`.
- The file bytes reach D3DX through `0x4cd30e` (static d3dx8 `D3DXCreateTextureFromFileInMemoryEx`, stdcall, 15 args;
  callers `0x47193c` ×2, `0x471b24` (meshes), `0x47cf22`); MANAGED pool ⇒ a recoloured texture survives device resets.

## Title menu (unlock-menu)

- Build `0x49a43d` → codes `0x9643358[8]`, count `0x9643510`; unlock mask `0x49a324` (scans 100 banks):
  bit0 = some bank occupied with GAME_MODE (`bank dword 0xb759`) == 3; bit1 = that bank also holds an item
  with `id>>6 ∈ 0xd49..0xd50` (sets `0x96432f4[bank]`). [doc, port `src/scene_title.c:61`]
- Rows: 0 NEW GAME (bit0 clear) · 5 NEW GAME (bit0 set) · 4 NG+ (bit0) · 6 SURVIVAL (mask == 3) · 1 LOAD
  (any occupied) · 7 ENCYCLOPEDIA · 8 SURVIVAL SCORE (`0x56e5788` ≠ 0 or bit0) · 2 OPTIONS · 3 EXIT.
  mask = 3 + a save ⇒ exactly 8 rows (5 4 6 1 7 8 2 3).
- Call sites: unlock scan ← build `0x49a46a` (only caller); picker filter ← `0x49b0b1`, `0x49b33c`. Picker
  confirm: NG+ checks occupancy only; Survival re-checks GAME_MODE 3 + the clear-item byte
  (`../openrecet/docs/findings/title-survival-RE.md` "NG+ / Survival picker"). [probe]
- Logic `0x49a59e`, render `0x49c644`; cursor `0x9643540`; sub-page `0x9643524` (1 picker, 2 options,
  3 encyclopedia, 4 records); fade `0x9643520`; dispatch at select-count 15. Codes 4/6 → picker filter
  `0x49b4f4` (GAME_MODE 3 + `0x96432f4`) and `0x964354c = 1` (NG+/Survival flag).
- save.dat = dump of arena `0x56e5770` (file offset = VA − 0x56e5770); header 0xb10; 100 banks × 0x2dfc8;
  bank checksum at +0x2dfc4 (stale ⇒ bank reset on load; restamp: `tools/craft_survival_save.py:76`).
  Finished-game flag `word 0x56e5788` (header +0x18).

## Camera (free camera, first person)

- Eye `0x73de31c..24`, target `0x73de328..30`, up (0,1,0); smoothed sources eye `0x438cc38`, target
  `0x438cc50`. Yaw `0x73de39c` (rad) eases toward **`0x56db060`** (0.0628 rad/tick) — write the target,
  not the yaw. FOV `0x73de3a0` (deg, 45).
- **S6 (as used by `mod.game.camera`)**: edit point = the post of the pose call `0x45bc0b` (inside render `0x45bbf9`;
  retail's pose runs unchanged — it calls `rand()` in its shake), then `0x40120c` rebuilds the view and `0x4424e7`
  follows. Cycle point `0x486c66` (after the `0x46f621` call `0x486c42`, and `0x48960d` at `0x486c61` when
  `0x438b924` == 0): clearing pressed bit 0x80 there keeps the dword at 2. The yaw steps a fixed 0.0628 rad/tick
  toward the target (`0x482ae7`, sim `0x48b850`); shop free-roam target = π. House 2D pass = `0x40c962` (4 sites in
  `0x4547ab`) — a mode's `draw()` goes after it. `bmp/dungeonbord.tga` isn't loaded in the shop (`mod.ui.native.panel`
  falls back to a drawn box). Text a mod draws fills retail's glyph cache (render scratch). openrecet
  `docs/findings/house-camera-and-modes.md`. [probe]
- Distance `0x438b774 + 0x695ef70(14)`, height `0x438b778 + 0x44e2c70(21)`, target-y add `0x69b2f78`
  (−1.8).
- Pose `0x441c3e` (eye = target + (sin yaw·R, H, −cos yaw·R), room clamp, 0.2 ease) → view `0x40120c`
  (LookAtRH → `0x73de29c`). Billboard matrix `0x438cdf8` = RotX(π/2−pitch)·RotY(yaw+π) by `0x4424e7`.
  House camera step `0x45bbf9` (pose unless `0x6a49998`/`0x6a46fa4`), then SetTransform VIEW + projection
  (fov, 4/3, 1.0, 350).
- **Mode**: save bank dword +0x2ce0c (`0x45105a4 + slot·0x2dfc8`) — persisted in the save. Cycle in the
  house free-roam tick `0x48670f`: edge `0x73dddd4 & 0x80` (pad D = "Button 4") → `(m+2)%4`; modes 0
  (R14 H21) and 2 (R18 H11.8, far 1100); 1/3 unreachable. Only when stage scene type
  `0x68dd3fc[stage·0x6cf]` ∈ 0..4. Dungeon/town cycle: none found [?].
- Stage class `0x438b4e8`: 0 follow, 1 event/cinematic (counter, decor, day end, Move Tables), 2/3 pull-backs.
- Player: party block `0x56da1b8`; Recette pos `0x56da1d8/dc/e0`; facing `0x56db05c` = pad angle − camera
  yaw (movement is camera-relative; camera forward = facing −yaw); octant `0x56dab00` (follows the facing). Sprite top
  3.42 (114 px × 0.03). Tear = party slot 2. Billboard leaf site `0x4564d4`, shadow quad `0x45ae17`; cc08 1 / 4 free
  roam, 0 counter list, cc04 display menu; door tooltip `0x56db004` = 7; retail's W = button E (pause). S7:
  openrecet `house-camera-and-modes.md` "Party, interaction, first person". [probe]
- Far planes per pass; char-body far = 2200 − ((b778 + 44e2c70) − 11)·75. Rooms are dioramas: off the
  ¾ angle they show the void (`docs/findings/study-toggles.md:33`). Prior art: port free camera
  `src/light_debug.c:253`.

## Named retail state

Exposed as `mod.sym` (`tools/symgen.py` → `core/gen/recet_syms.c`: the functions named in
`profiles/en-1.108/functions.tsv`, body-hash-verified at bring-up, + every typed vars.json entry).
`../openrecet/tools/drive/vars.json` — 300+ named globals (scene `0x438b1c0`, dlg, pause, stage, day,
gold, merchant level, options, actors table `0x76b970 + i·0xba4`, …), most probe-validated. The binding
generator (S2) imports it.

## World bindings (S11 — `core/lua/world.lua`)

Sources: openrecet `item-table.md`, `customer-service-haggle-RE.md`, `merchant-guild-RE.md`, `encyclopedia-RE.md`,
`news-daily-RE.md`, `audio-backend.md`, `bosses/combat-core.md`, `tools/save_arena_map.json`, port `src/`. Bank = the
working bank `0x44e3798 + slot·0x2dfc8`, `Bd X` = its dword X. Tags: [probe] = read live in S11's tests on a probe
scenario; [port] = ported / golden-checked in openrecet, read here without a dedicated probe.

- **Items** [probe]: records `0x95d37d0 + slot·0x2cc` (count `0x5c80ac` = 571): +4 price, +8..14 atk / def / matk / mdef,
  +0x20 rank, +0x28 attr mask, +0x34 id, +0x38 category (id / 100), +0x4a name, +0x8a plural, +0xca / +0x1ca description
  lines; id → slot `0x4681f6` (pure). Category names `0x963e5f8 + c·0x20`. **Handle** (storage / bag / grid) =
  `id << 6 | flags`: low nibble +N (printed `"%s+%d"` for any item), bit 4 unappraised (shown as the `???` record above,
  `0x46b5d1`), bit 5 an adventurer's own gear.
- **Storage** `Bd 6..` (count `Bd 0xaec6`), bag `0x438b5ec` (size `0x5c5a98`); **display grid** `Bd 0x4e26` (15 × 20
  cells); tables `0x438bfb4`, tier `Bd 0xb378`, vending `Bd 0xb1d4 + t` [probe].
- **Customers** [probe, buy-35pct-accept]: id `0x730b56c`, kind `0x730b5a8`, state `0x730b534` (kinds 0 / 2: 1 line,
  2 greeting, 3 pick, 6 price, 15 decide, 7 accept, 8 pushback, 9 walk-out; other kinds number their own machines),
  item `0x730b5a4`, ask `0x5c6bb8`, base `0x5c6bc0`, offer `0x730b574`, target `0x730b588`, round `0x730b584`;
  records `0x6a5ea90 + id·0x2c670` (+4 name: Louie 2, Guildmaster 11, Old Man 15); closeness `Bd 0xb484 + id`;
  grade `0x460672` (reads globals only).
- **Dialogue** [probe, intro-dialogue-lines]: the line on screen = rows `0x73652b8 + r·0x100` from `0x73a6a38`, count
  `0x73a6bd0` (only while `0x438b1c8` ≠ 0); portrait `0x73a3e10`; script id `0x5c7a2c / 30`; start `0x44ba2c (g, n, mode)`.
- **Audio** [probe: bgm]: current BGM `0x5d1960`, swap `0x499200 (track)`, files `0x5d190c[21]`; SE request `0x499519 (res)`,
  voice slot `0x49933c (path)`, fade-out `0x499538 (d)` [port].
- **Guild** [probe, guild-sell-expansion]: mode `0x9642c00` (no 3), cursor `0x9642c04`, options `0x9640624[0x5cfab4]`
  (types 0 Buy 1 Sell 2 Talk 3 Fusion 4 Leave 6 Expansion), expansion cost `0x5cfad4[tier]`.
- **Encyclopedia** [probe, pause-encyclopedia]: seen flags at bank `+0x279d8 + r·0x48`, `+7 + subindex` (not +8;
  openrecet encyclopedia-RE.md fixed); completion `0x964c420 / 0x9643688` (set by the page's setup).
- **News** [probe]: active `bank + 0x275c8 + i·0xc` (+0 item, +4 id, +8 trend i8, +9 days), headlines
  `bank + 0x2a6c4 + r·0x100` (count `Bd 0xa9b0`), booms `bank + 0x2dde4`, trend `0x4361b2 (handle)` — **writes the
  debug-text screen** (`0x451874`, render scratch).
- **Calendar** [probe]: day `Bd 0xb0fb`, time `Bd 0xb0fc`, payment day `Bd 0xb0fa`, EXP `Bd 0xb0fd..ff`, level `Bd 0xb100`.
- **Actors** [probe, dungeon0-wipe]: `0x76b970 + i·0xba4`, 128: +0x3f0..f8 pos, +0x420 yaw, +0x424 type, +0x428 use,
  +0x42c / 434 HP / max, +0xa54 AI state, +0xae0 level.

## Pause menu entry, save hooks, roster slots (S13)

- **Pause list** [probe, tests/lua/store.lua]: built by `0x47f2f6` (one caller): entry types dword[8] `0x74b2844`, count
  `0x73e154c` (≤ 7 in retail), cursor `0x74b2878`, press animation `0x74b2870` (commit at 15), page slide `0x74b2880`
  0..10 + direction `0x74b2884`, row pitch `0x5cc678` = (11 − count)·12. An unknown type (7): its label cell in
  `pause.tga` is transparent; update `0x47fa76` and render `0x4820ba` dispatch nothing; the nav `0x480614` closes the
  pause at animation 16 — the loader takes the tick at 14 and opens the slide itself. The render's hand `0x435747` is
  drawn last (our page goes in before it). openrecet `probes/mod-loader-s13-pause-entry-store.md`.
- **Save calls** [probe]: commit `0x4905a8(slot)` (5 sites; −1 = header only), load `0x490259(slot)` (1 site: the
  picker), bank backups `0x47f172(i)` / `0x47f1a0(i)`, Clear Save Data `0x4902aa`; bank checksum = dword `0xb7f1`.
- **Roster slots** [probe + port]: the closeness array (bank dword `0xb484 + slot`) is indexed by roster slot: active
  records 2..49 in order (`+0x514c` ≠ 0), three slots each for 13..17. Budget `0x45ecc0(id, slot)`.

## Deals, orders, time (S14)

Facts + measurements: openrecet `probes/mod-loader-s14-deals-orders-time.md`.

- **Price decision** [probe, shop-session-week3 + three more]: state `0x730b534` 15 → 7 accept / 8 haggle-back / 9
  walk-out / 40 over budget, inside one tick, in kinds 0 / 1 / 2 / 4; closeness word `Bd 0xb484 + slot` changes on that
  tick; the accept is paid at 7 → 10 (`0x4606fc`: EXP rows `0x730b194` types / `0x6a5ea78` values, count `0x730b5bc`,
  timeline `0x730b5c0`); combo `0x730b5c4`; level-up latch `0x730b53c`; tutorial flags bank bytes 179308 / 179310.
  `on_deal` = a post on the loop's sim call `0x4536cb` comparing the tick's before / after.
- **Orders** [probe, order-deadline-missed]: slots `bank + 173560 + 20·i` {active, kind, days, s16 slot, s16 customer,
  qty}; kind name `0x6a5db98 + 76·kind + 32`; the morning countdown `0x45e67e` has one call site (post = on_morning).
- **Time** [probe, town-rounds-week3, dungeon0-wipe]: period `Bd 0xb0fc`, owed stop `Bd 0xb382`; map cursor
  `0x9643684`, destination states `0x9643588[7]`, closed flags `0x964362c[7]`; map render `0x49e3a3` (on_draw "map").
- **Visit queue** [probe, order-return-sale]: records `0x730aca0 + 24·i` {customer, roster slot, kind (0 plain, 2 new
  order, 3 / 4 order pickup on time / late), order kind, qty, days}, count `0x730ac98`; visit p serves
  `queue[0x730b1a8[p]]`; `0x730b528` = visits started. An order due today lives only here from the opening on.

## Save pickers (S15)

Facts + measurements: openrecet `probes/mod-loader-s15-save-pickers.md`.

- **Pause Save page** [probe, newgame-plus]: the nav `0x480614` runs the per-type init at press animation 15; type 3
  sets cursor `0x74b2834[0x74b288c]` = header `0x56e578c` (the last slot loaded / saved, persisted in save.dat) and
  top row `0x74b2820[..]` = cursor − 2 (≥ 0). After New Game + it is the source save. `on_picker` = a post on that call.
- **Ending picker** [probe, ending-week5-paid]: scene 7 `0x49db8a` → Yes → `0x4808e2` (one site) opens the same
  picker without setting the cursor (it read 0 = file 001); the nav `0x47f5bc` is shared.
- **Overwrite box** [probe]: `0x434def(text, cancellable, cursor)` (cursor 0 Yes / 1 No → `0x438ac24`; text split at
  `<BR>`, rows of 256 at `0x438af3c`, copied at the call); the picker's A on an occupied bank (`+8` ≠ 0) opens it.
- **Mode 3** (`0x41ee24`, its "save clear data" writes bank `0x438b1e0` = 0) is dead in retail (openrecet engine-quirks
  §170): no hook.

## Classic+ rest (S16)

Facts + measurements: openrecet `probes/mod-loader-s16-classic-rest.md`.

- **Budget check** [probe, shop-session-week3 6/6 decisions]: request `0x464af0` / order return `0x463cfb` state 0xf:
  a third offer's −1 point first, then `(float)(budget·N)·1.2 >= ask` (N = `0x730b5dc` for orders, 1 for requests;
  budget `0x45ecc0`) or 0x28. The tutorial flag skips the request's check only. `customers.limit()` = this, read live.
- **Gear stats** [code + 660-handle check]: `0x48093f(h, int out[4])` — record +8..+0x14, +N on the largest positive;
  pure, called directly by `items.stats`. Record +0x2c = equip type.
- **Item window** [code + live]: `0x469b3a(float x, float y)`, handle `0x734b998`, rows at y + 368 / 394 / 420 / 446;
  `items.on_window` = a typed post hook on it (render only). Item Details (Button 3) = `0x46a336`.
- **Market / guild render** [live]: scene `0x494a73` (site `0x490e3a`) = `on_draw(fn, "guild")`; `0x493616` is only
  the fusion page.
- **News text** [live]: `active()` bodies keep `<` + 2 bytes; `news.text` splices the target's plural like the
  generator.


## Portraits, combo, late orders, dungeon HUD, text, events (S17)

Facts + measurements: openrecet `probes/mod-loader-s17-combo-and-late-orders.md`, `mod-loader-s17-dungeon-hud.md`,
`mod-loader-s17-text-and-scenes.md`.

- **Portraits**: customer record +0x44 = grp names (20 × 0x100, count +0x5144), e.g. `ivent/03lui_00.tga` (512²);
  `assets.load` = retail's loader into a slot of group 0x52 (retail frees groups 1..17 / 0..29 only), after an existence
  check (`fopen`, then the archive read `0x4346bf`) and a free-entry check of the 200-entry table (`0x47183b` and a
  missing file both MessageBox).
- **Combo** `0x730b5c4`: zeroed by the opening `0x45edaa`, 8 / 40's first tick, pickup 17 `0x46443e`, master state 11
  `0x463716` (every tick), a later-offer accept `0x4606fc`; read only by `0x4606fc`. on_combo_break = tick post.
- **Late orders**: queue kind 4 → `b5a8` 5 at `0x463314` (imm `0x46331a`); pickup line 16 `push` at `0x463dae`
  (imm `0x463daf`); accept's closeness add `0x46467b` (3 bytes); current queue record `0x730ac94`.
- **Dungeon**: drops `0x6956cb0` (200 × 0x94), reach `0x56dae40`; project `0x490c78`; HUD pass `0x40a765` → `0x407cac`
  at `0x40a9e0`; boss floor `0x4319d6`, boss type `0x431990`; party billboard `0x4564d4` (colour `[esp+0x10]`), Tear's
  glow `0x4571c7`, shadow `0x45ae17`.
- **Text / events**: tuto records `0x5d1fc8 + 0xe740·lesson + 0x128·i`; line pointer `0x730b270`; script walk
  `0x46c320` (callers in the tick `0x4536cb` and the scene-5 runner); held pad byte `0x73dddd0` (0x40 = Button 3 =
  fast-forward on a seen script); seen bank `+0x2d3a0 + 60·g + s`; loop `Bd 0xb0f9`.

## Adventurers' gear, debt, trips, discard, window table (S18)

Facts: openrecet `probes/mod-loader-s18-adventurer-gear.md`, `-debt-and-trips.md`, `-shop-tables.md`.

- **Gear**: bank + 183768 + 108·customer (customers 2..9 = adventurers 0..7): +0 level, +4 worn ×5, +0x18 kept ×5.
  Shelf pick `0x461303` (budget call `0x46169c`, handle `[ebx]`); sale `0x460b93` (calls `0x465c50` / `0x4651ea` /
  `0x464850`; return unused); upgrade-box hint `0x5c6c34` (written `0x466759`); order pick `0x5c6bc8`.
- **Debt**: amounts `0x48d997` (exit `0x48da6c` = `8b c7 5f 5e c3`); cache `0x74b2f4c`, paid `0x74b2f48`, short
  `0x74b2f10`, broke `0x74b2f54`. The day summary (`0x48da71`) runs off the engine thread: no Lua hooks there.
- **Trips**: departure `0x45c31b` (6-byte `inc`), exits `0x44330b` / `0x48f9b0`, map guild gate `0x49df0d..0x49df21`.
- **Discard**: pause Items `0x47ff40` (choice flag `0x74b28a4`, cursor `0x74b28ac`), render `0x48196b`; stage kind
  `*0x68dd2f0` (0 house); drop queue `0x438b550` / `0x438b554[20]` (read `0x48b844`, cleared `0x47f2f6`, `0x436623`).
- **Tables**: origins `Bd 0xb384 + 2t`, types `0x438bfcc`, count `0x438bfb4`, tier `Bd 0xb378`, defaults `0x5cf864`,
  cell map `0x74b28e8` (20 × 15, built by `0x48960d`); load into the working bank `0x490259`.

## Load-thread IO, anim rows, skill start, ice record, guild menu art (S24)

openrecet `docs/findings/probes/mod-loader-s24-polish.md`.
- **Load thread**: nowload `0x6a49958`, dialogue load `0x6a49960`; retail's CRT is single-threaded — its loader
  `0x47193c` / archive reader `0x4346bf` (decompress `0x4349e5`) must not run on the engine thread while either is set.
- **Anim rec** (party `0x56da1b8 + 2352`): `+0` shown row, `+20` the id the setter `0x482a51` compares; tick
  `0x482a71`; LUT rows 20 × `0x100` dwords, `0x3ff` = hold, `−1` = loop; free rows: kensi 6.., caillou 5.., felm 7...
- **Skills**: keys `0x489d52` → start `0x489c79` (index `party + 3872`); Caillou's attack state `0x497e3a` (charge
  `+3644`, released flag `+3648`); record 97 (ice) timer `+0x98` (rises at 70).
- **Guild menu**: render `0x49404b` (panel `item_win.tga` (0, 0, 400, 320) at (256, −8)), hand slot `0x73cc770`
  (`0x435747`), event window slot `0x735dc30`, chrname slot `0x73a3dd8`; map layout `0x5fd590 + 12·i`.
