# Steam Deck — workflow, knowledge, Recettear results

Single source for Deck work. Part 1 is engine-agnostic (sibling projects — `../sotes-mod-loader`,
`../chantelise-foss`, opensummoners — mirror it; copy `tools/deck/` as is). Part 2 is Recettear. First measured
2026-12-05 on the owner's Deck.

## Part 1 — workflow (any Proton game)

### Access
- `ssh deck@steamdeck` (user, owns Steam) and `ssh root@steamdeck` (uinput, sysfs, debugfs). Host override:
  `DECK_HOST`.
- Game Mode = gamescope + Steam (gamepadui). A command acting on the session needs
  `XDG_RUNTIME_DIR=/run/user/1000 DISPLAY=:0` (Steam's Xwayland); `tools/deck/deck sh '…'` sets both.
- **The owner may be using the Deck.** `deck shot` before driving; if another game is on screen, stop (no keys, no
  refresh / TDP changes). Restore every sysfs value you change; `deck input-stop` at the end.

### `tools/deck/deck` (nothing installed on the Deck; one ssh per command)
| command | what | how |
|---|---|---|
| `shot [OUT.png]` | what the panel shows (Steam UI or game) | `gamescopectl screenshot` |
| `key K[:ms] … wait:ms` | keyboard taps to the focused window / Steam UI | root daemon `input_daemon.py`: ONE persistent uinput keyboard |
| `launch [APPID] [--option N]` | start a game; answers Steam's launch-option chooser (row N → "Ask me each time") | `steam -ifrunning steam://rungameid/APPID` in the FOREGROUND |
| `stop` | kill the game's processes (not Steam) | pgrep on `steamapps/common/<Game>/` |
| `refresh [HZ\|reset]` | panel refresh; prints the DRM mode | `gamescopectl debug_set_fps_limit HZ` |
| `fpslimit [N]` | the `GAMESCOPE_FPS_LIMIT` root atom (no effect seen; use `refresh`) | xprop |
| `tdp [W\|reset]` | APU power cap | amdgpu `power1_cap` |
| `power [--secs N]` | per-second APU W, battery W, GPU / CPU MHz, GPU busy, temp, fan, the game's CPU % + averages | sysfs sampler |
| `lua 'code'` / `lua ping` | a loader dev server on the Deck (`devserver=PORT` in the game's cfg) | python socket over ssh |
| `awake [SECS\|off\|status]` | keep the Deck awake during long tests: an F24 tap every SECS (120) | the input daemon's thread; every uinput event bumps gamescope's `GAMESCOPE_INPUT_COUNTER` root atom, the activity Steam's idle dim / screensaver / suspend watch (one tap = +2). Off with `awake off` / `input-stop` |
| `info` | model, SteamOS, panel rates, AC / battery | |

Traps met (each cost a failed run):
- **Steam swallows the first key from a new input device** (it switches its button glyphs to keyboard). One-shot
  uinput devices lose keys at random → the persistent daemon.
- **No virtual gamepad.** A persistent fake Xbox pad = an external controller to Steam: an "External Controller
  Translation" notice, and it can take player 1 from the Deck's controls.
- `steam … &` / `nohup` inside an ssh session dies with the session: run the URL call in the foreground (it
  returns at once).
- The `GAMESCOPE_DYNAMIC_REFRESH` root atom reads back fine but does **not** switch the panel;
  `gamescopectl debug_set_fps_limit HZ` does (a rate the panel has → mode change; else a frame limiter at the
  current mode, e.g. 30 at 60 Hz). Steam re-applies its per-game refresh when the game gains focus: set the
  refresh after the game is up, twice if a test starts right after a launch.
- After any limiter change, a 60 Hz game's Presents may stop blocking (gamescope drops the throttle at limit =
  refresh). Don't read "no blocking" as "no vsync".
- **Idle:** with no input Steam dims (AC 900 s / battery 300 s, `config.vdf` `IdleBacklightDim*`), shows its
  screensaver (another game's art: it looks like someone else is playing) and suspends (AC 3600 s). A running game
  doesn't stop it. `deck awake` before any long test.
- **Audio capture:** record the speaker sink's monitor, `pw-record -P '{ stream.capture.sink=true }' --target
  <sink id>` (`wpctl status`), not the game's stream node (that one gave exact-zero gaps). While the Deck is muted the
  game's stream carries digital silence: check the volume before reading silence as a bug. Identify music by
  cross-correlating 3 s windows against the track file (corr ≈ 1.0 + the track offset; SEs / voices ≈ 0.1).
- `gamescopectl help` lists everything (screenshot, scaling filters, focus_info, backend_info: presents queued).

### Power: what can be measured
- On AC there is **no system-power sensor**: `steamdeck_hwmon` reports only the USB-PD contract (`curr1/in0`),
  the battery's `current_now` is charge current. Compare configurations by **APU power** (amdgpu `power1_average`,
  SoC incl. CPU + GPU; the part settings change; panel and the rest are constant). Absolute battery draw = the Deck
  unplugged: `deck power --secs 300` → `bat_w`.
- Knobs (root sysfs; Steam's QAM sets the same; stock values in brackets — restore them):
  - TDP: `/sys/class/hwmon/hwmon*/power1_cap` of amdgpu (µW) [15000000];
  - GPU clock: `device/power_dpm_force_performance_level` [auto], `manual` + `pp_od_clk_voltage` `s 1 MHz`, `c` [s 1 1600];
  - CPU: `cpufreq/scaling_max_freq` [3501250], `energy_performance_preference` [balance_performance];
  - panel refresh: `deck refresh` [60; LCD 40–60, OLED 45–90].

### Proton facts (Proton Experimental 11.0, SteamOS 3.9.5)
- `d3d8` = wined3d's builtin unless `PROTON_DXVK_D3D8=1`; `d3d9/10/11` = DXVK. A game-folder `d3d8.dll` is ignored
  by default (Proton sets no d3d8 override).
- Per-exe DLL override without launch options: in `steamapps/compatdata/<appid>/pfx/user.reg`
  `[Software\\Wine\\AppDefaults\\<game>.exe\\DllOverrides]` `"d3d8"="native,builtin"` — the same form Proton
  ships for other games (`rayne1.exe` `d3d8=native`). Edit with the game closed (wineserver rewrites the file).
  The prefix exists only after the first launch. Fallback: Launch Options `WINEDLLOVERRIDES="d3d8=n,b" %command%`.
- Wine's `EnumDisplaySettings` reports 60 Hz whatever gamescope runs the panel at: a game can't read the refresh;
  measure it from Present timing (below).
- **DirectMusic (dmime builtin; Proton Experimental 11):** a segment loaded from a `.wav` has `mtLength` 1 and loop
  points 0-0; each pass of a repeating segment is one `IDirectSoundBuffer_Play(buf, 0, 0, 0)` on the segment's
  single buffer, without a rewind. A repeat that lands while the last pass still plays is a no-op → that whole pass
  is silent (music / silence alternate); a buffer stopped mid-track resumes from there on its next play. Any
  2000s game that loops wave segments gets this; Recettear's fix: Part 2, `core/bgmloop.c`.
- Steam Cloud check before staging a test save: no `userdata/<id>/<appid>/` after a launch = no cloud for the app.

### gamescope throttles Presents — engines with a tick-per-Present loop slow down
gamescope blocks a game's Present until the frame's vblank, at the panel rate AND at Steam's frame limiter,
whatever the game's own vsync (`vsync=off` measured: no change). A loop that ticks once per Present with no
catch-up then runs at the display's rate. Seen in Recettear (Part 2); check any 2000s engine the same way:
ticks/s at `deck refresh 40` vs 60. The fix pattern (`core/pace.c`): measure the display from the Presents'
return times (a blocking Present returns on a vblank), present only the last tick before each vblank (its block
< 1 tick), skip the tick after a long block (breaks the lock where every tick runs late), probe upward every few
seconds (a burst of Presents on every tick; the length scales with 1/(1 − cap/60) to overfill the ~2-frame queue).

## Part 2 — Recettear (Steam 70400, Deck LCD, SteamOS 3.9.5)

### Status
| | result | evidence |
|---|---|---|
| Valve rating | **Playable** (glyphs don't match the Deck; external controller not primary) | deck compat API, 2026-12-05 |
| ProtonDB | Gold, 73 reports, trending Platinum | `protondb.com/api/v1/reports/summaries/70400.json` |
| Vanilla, Proton Experimental 11.0 (Steam's pick, no compat tool set) | boots, intro video plays, title, load, shop; 1024×768 window scaled to 800 high (pillarboxed) | screenshots, this session |
| Mod loader 0.2.0+ | works with **no launch options** (prefix override): 1280×800 16:10 widescreen, every mod loads | `rml.log`, screenshots |
| **Speed at < 60 Hz, vanilla** | **the game runs at the refresh**: 39.5 ticks/s at 40 Hz (66 % speed), 49.9 at 50, 31 under a 30 fps limit | `backend=d3d8` passthrough + dev server |
| Speed with the loader (`pace=auto`, d3d9) | 60 ticks/s at 40 / 45 / 50 / 55 Hz and the 30 fps limit (presents 40 / 44 / 50 / 55 / 30); back to 60 → uncapped | `mod.gfx.pace()` + tick counter |
| **BGM on Proton 11, vanilla** | **broken loops**: a shop track (`close.wav`, 48.4 s) plays, then **48 s of silence**, then plays; after a scene change a track resumes where it last stopped (title from 43 s) | sink-monitor recordings, cross-correlated with the files (corr 1.00) |
| BGM with the loader (`bgmloop=auto`) | seamless: 3 loops, junctions 1 ms (the first loop cuts the last 0.1 s); title / shop swaps start from 0 | same; `[bgmloop]` in `rml.log` |
| Pixels with the loader | 1:1: window, d3d9 output and game target 1280×800 (scale 1, no downsample), gamescope gets a 1280×800 window on the 1280×800 panel (no compositor scaling) | `rml.log` `[gfx]`, `xwininfo` on `:1` |
| Pixels vanilla | 1024×768 stretched to 1066×800 (×1.04, soft). Crisp option: QAM → Scaling Filter **Integer** (1:1, black border) | |
| Saves / config | `save.dat`, `recet.ini` in the game folder (Linux side); no Steam Cloud | |

### Power (APU W, shop scene, 30–40 s averages, on AC)
| configuration | APU W | notes |
|---|---|---|
| vanilla title, 60 Hz | 3.4 | |
| vanilla shop, 60 Hz | 3.7 | wined3d |
| loader shop 60 Hz, powersave on / off | 3.8 / 4.0 | DXVK d3d9; within noise (±0.3) |
| loader shop 40 Hz cap, powersave off / on | 3.9 / 4.2 | no saving: the game still renders 60 ticks, only Presents drop |
| loader shop, 30 fps limit | 4.1 | |
| **TDP 3 W** (QAM "Thermal Power Limit") | **3.2** | −23 %; 60 ticks/s held in the shop (GPU 200 MHz, 66 % busy). Dungeon (3× the draws) not measured |
| EPP `power` / + CPU max 1.4 GHz / + GPU 200 MHz | 3.6 / 3.5 / 3.6 | |
| dungeon (Jade Way 1F, Louie idle, loader 60 Hz): TDP 15 / 4 / **3 W** | 3.95 / 4.06 / **3.31** | 60 ticks/s at all three (20 s each). 3 W: GPU 203 MHz 40 % busy, CPU 1.5 GHz, game CPU 59 %. A fight with a crowd not measured |

Reading: the SoC idles near its floor (GPU at 200–500 MHz, 10–25 % busy); refresh / limiter / powersave change
nothing measurable. The battery levers are the panel's brightness (not measured on AC) and a TDP cap. Total draw
unplugged: not measured yet (human queue below).

### Recommended Proton
**Proton Experimental 11.0**, build `experimental-11.0-20261203b` (Steam's default pick for Recettear on SteamOS 3.9.5,
December 2026): every result on this page is on it.  The launcher reads `compatdata/70400/config_info` + the tool's
`version` file and shows the Proton the game last ran on; outside the 11.0 series it warns.  If a future Proton breaks
the mods: *Play stock* (or hold L1) still starts the game; pick **Proton 11.0-3** in Recettear → Properties →
Compatibility — **tested 2026-12-06**: loader up, shop, `close.wav` loops seamless (2 junctions), same prefix
(`11.0-100`, no conversion).  Steam's list then: Default (Experimental), Proton Stable, GE-Proton9-25, Experimental,
11.0-3, 10.0-4, 9.0-4, 8.0-5, 7.0-6.  10.0 / GE untested.

### Recommendations (players)
- Proton: Steam's default (Proton Experimental 11) runs the game. **Vanilla music doesn't loop properly on it**
  (silent pass after each pass, mid-track resumes). Fixes: the loader (`bgmloop=auto`, on by default under Proton),
  or GE-Proton (its protonfix installs native DirectMusic; untested here).
- Vanilla: keep the Deck at **60 Hz with no frame limit** — at 40 Hz the game runs at ⅔ speed. Scaling Filter
  Integer for sharp pixels.
- With the loader: any refresh / limit (pace=auto keeps the speed); **TDP 3 W** for battery (60 ticks/s held in the
  shop and in a dungeon; 4 W saves nothing over stock). If a crowded fight stutters, 4 W.
- Install: `install-steamdeck.py` (below).

### Install for players
**The launcher (Linux build):** Desktop Mode → download `RecettearModLauncher` from the latest release → double-click
→ *Install Recettear Mods* → Return to Gaming Mode.  The setup (also `RecettearModLauncher --setup` from a terminal):
loader (the DLL is embedded in the binary), the Display mod, Deck defaults in `rml_loader.cfg` if missing
(`display=borderless aspect=fill vsync=on pace=auto powersave=auto`), the prefix override (backup
`user.reg.rml-backup`), a copy of itself in `~/.local/share/recettear-mod-loader/`, a menu entry, and the **Recettear
Mods** non-Steam shortcut (`--gamemode`, our own artwork; `shortcuts.vdf` backed up once as
`shortcuts.vdf.rml-backup`).  Steam reads shortcuts when it starts (Game Mode's return restarts it; a running Steam
does not overwrite the file on exit — measured).  Starting the downloaded copy again = setup again (refreshes the
loader and the installed launcher).

**The Configuration Tool → our launcher:** setup puts the Windows launcher build in as the game's `custom.exe`
(original kept as `custom.exe.rml-orig`; the Linux binary embeds it).  Steam's *Launch Configuration Tool* then opens
our controller screen under Proton (full screen in gamescope, pad via XInput, the d3d8 override set through Wine's
registry API), with **Game settings** = the tool's options that still matter (`recet.ini`; mapping measured, openrecet
`docs/formats/recet-ini.md`) and **Original configuration tool** (keys and pad buttons).  Screen mode, resolution,
window position and the FPS limit are listed as handled by the loader.  Play from there starts `recettear.exe` in the
same Proton session.  Tested on the Deck: tool → launcher full screen, pad nav, a recet.ini toggle, Play (loader up).

**Default mods:** every mod we ship (display, wardrobe, free-camera, first-person, unlock-menu, rebalance,
wide-backgrounds, hd-textures, summoners — rebalance's balance options are off in its own mod.toml, its QoL on;
hd-textures leaves the pixel-art sprites alone unless asked; summoners stays off without Fortune Summoners).  Setup updates an installed mod only to a newer
version (never a downgrade).

**Game Mode** (the shortcut; also any gamescope session): Play with mods / Play stock / Mods on-off / Settings
(display, aspect, vsync, pacing, power saver, music fix, keep-active; ◀ ▶ change) / Update mods.  Pad (a press = one focus step; the same press from a second device within 40 ms is dropped — Steam mirrors an
external pad as its own virtual one): Steam Input's virtual Xbox pad from `/dev/input` (readable by the deck user; the touchscreen and audio devices aren't, which doesn't
matter), keyboard and touch too.  Play = `steam steam://rungameid/70400`, then the launcher closes; Steam then shows
Recettear's own launch chooser (Play / Configuration Tool) unless the player set a default there.  Stock parks the
loader as `d3d8.dll.rml-off` (the game exactly as shipped); the choice sticks for the Recettear tile.  **Safe boot:**
holding L1 (any XInput pad) or Shift at the game's start = a one-time passthrough run (`[loader] safe boot` in
rml.log; `safeboot=0` turns it off).  Under Proton only L1 works (Wine learns key state from its own windows; the
pad's state is read from XInput, ≤ 600 ms poll under Wine, +0.3 s boot when a pad is connected; one check on Windows).

Tested on the Deck (2026-12-06): setup over ssh (`--setup`) on the existing install, Steam restart keeps the shortcut,
the shortcut starts the launcher full screen at 1:1 (layout scaled to 1280×800: Xwayland reports scale 2), keyboard
nav, Play with mods (loader up), Play stock (1024×768 original menu, rml.log untouched), safe boot with a held L1 on a
temporary uinput Xbox pad (steady hold and with stick traffic), a normal boot after it (mods on).

**Konsole alternative** (`steamdeck/install.py`, no launcher, no shortcut):
```
curl -L https://raw.githubusercontent.com/Francesco149/recettear-mod-loader/master/steamdeck/install.py | python3 -
python3 install-steamdeck.py --mods display,wardrobe,free-camera   # / --all / status / uninstall [--purge]
```
Tested on a fake Steam layout and on the Deck (`install --dll` ×5).

### Controls
Retail reads pads through DirectInput: Up / Right / Down / Left (D-pad or left stick), 5 buttons, Skill 1..5 — no
right stick, no triggers.  Steam Input's virtual pad = A B X Y LB RB View Menu L3 R3 = buttons 0..9 (openrecet
`docs/formats/recet-ini.md` "Pad codes"), so the game's default puts **Pause Menu on LB** and no Skill on the pad.
- **Recommended buttons** (setup applies them when `recet.ini` still has the game's own; Game settings → Controller
  toggles them; a layout set in the original tool is kept): A confirm · B cancel · X item details · Y camera ·
  **☰ (Menu) pause** · LB / RB / View / L3 / R3 = Skill 1–5.  Measured under wine with a uinput Xbox pad: Menu →
  `0x100`, LB..R3 → `0x200..0x2000`.
- **Right stick / triggers:** the loader reads XInput (`mod.input.gamepad()`, API 1.18).  Free camera: right stick
  turn / zoom, LT / RT height, R3 reset; First Person: right stick look (Options → First Person → Stick Speed), R3
  levels.  Skill 1 / 2 (LB / RB) still turn in both.  Measured under wine (uinput pad, the shop): turn / zoom / height
  / reset, look yaw + pitch, level.
- Steam Input layout: Steam's default Gamepad template is right (no custom layout needed).  Back grips are free for
  the player (e.g. L4 / R4 = LB / RB to turn the camera without leaving the stick).
- Test pad: `tools/pad/xpad.py serve FIFO` (a uinput Xbox 360 pad for wine runs; not in Game Mode — Steam would take
  it as an external controller).

### Community issues (ProtonDB / Steam threads, read 2026-12-05) and our status
| issue | community fix | here |
|---|---|---|
| no audio (Proton ≤ 7) | GE-Proton / `protontricks 70400 directmusic` | audio works on Proton 11 (BGM, SEs, voices) |
| BGM plays once, no loop (stock 9 / 10) | GE-Proton 10 (protonfix: dmime dmloader dmsynth dmusic dsound dswave native, `sound=alsa`, `PULSE_LATENCY_MSEC=60`) | still on 11: a silent pass after each pass (wine dmime); **fixed by the loader** (`core/bgmloop.c`) |
| audio lag / crackle at start | fullscreen in the config tool; prefix wipe | not seen (no listening test) |
| fullscreen crash | start windowed | `winmode=1` default worked; the loader's borderless at 1280×800 |
| config tool `custom.exe` not controller-driven | touchscreen / desktop | Steam shows a chooser (Play / Configuration Tool) on every launch |
| speed at 40 Hz / frame limit | — (no report found) | **found here**; fixed by the loader's pace |

Sources: ProtonDB app 70400; umu-protonfixes `gamefixes-steam/70400.py`; Steam threads
4031347532799758254, 5595176692475899501; PCGamingWiki "Recettear: An Item Shop's Tale".

### Open / human queue
1. Unplug the Deck, game in the shop: `tools/deck/deck power --secs 300` at 60 Hz, then TDP 4 W + 40 Hz →
   absolute battery W (hours = 40 Wh / W).
2. Listen with the loader: the shop music loops without a hiccup (stay > 50 s in the shop; the first loop may lose
   0.1 s), and the title music starts from its beginning after Exit Game. Tracks loop: measured; ears: not yet.
3. TDP 3 W in a crowded dungeon fight (idle 1F measured: 60 ticks/s): play a fight at QAM TDP 3 W, does it stutter?
4. Released as **v0.5.0** (2026-12-06; boss retry API; v0.4.1 label font fallback, v0.4.0 before): the public download (`releases/latest/download/RecettearModLauncher`) =
   the tested build, `--setup` from it OK.  Still to do by hand: the Desktop Mode browser download + double-click.
5. With your hands on the Deck: *Recettear Mods* and *Launch Configuration Tool* with the real D-pad / stick, A / B
   (a uinput test pad passed both); hold the real L1 while Recettear starts → original 1024×768 menu (safe boot).
6. Controls with the real Deck controls (Steam Input's virtual pad): ☰ pauses, LB doesn't; Free: right stick /
   LT / RT / R3; First Person: right stick / R3.  **Tested 2026-12-06 with a temporary uinput Xbox pad** on the Deck
   (v0.4.0 `--setup`: recet.ini stock → `pad18=51 skill10..14=48 49 50 52 53`; pad A opened Load Game, LB no pause,
   ☰ pause menu, Free turn / zoom / height / reset, First Person look / level); the real controls not yet.
