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

Reading: the SoC idles near its floor (GPU at 200–500 MHz, 10–25 % busy); refresh / limiter / powersave change
nothing measurable. The battery levers are the panel's brightness (not measured on AC) and a TDP cap. Total draw
unplugged: not measured yet (human queue below).

### Recommendations (players)
- Proton: Steam's default (Proton Experimental 11) runs the game; nothing to pick. The community's GE-Proton advice
  dates from Proton ≤ 9 (music not looping; GE's protonfix installs native DirectMusic). **Music looping on
  Proton 11 is unverified** (the capture attempt recorded another game).
- Vanilla: keep the Deck at **60 Hz with no frame limit** — at 40 Hz the game runs at ⅔ speed.
- With the loader: any refresh / limit (pace=auto keeps the speed); **TDP 4 W** for battery (3 W held 60 in the
  shop; 4 W leaves dungeon headroom until measured).
- Install: `install-steamdeck.py` (below).

### Install for players
Desktop Mode → Konsole, game closed, the game started once (it creates the Proton prefix):
```
python3 install-steamdeck.py              # from the release zip: its d3d8.dll + the display mod
curl -L https://raw.githubusercontent.com/Francesco149/recettear-mod-loader/master/steamdeck/install.py | python3 -
python3 install-steamdeck.py --mods display,wardrobe,free-camera   # / --all / status / uninstall [--purge]
```
It finds the game in every Steam library (SD card too), writes `d3d8.dll`, the mods (registry, sha256-checked,
`rml_installed.json` = the Windows launcher's manifest), Deck defaults in `rml_loader.cfg` if missing
(`display=borderless aspect=fill vsync=on pace=auto powersave=auto`) and the prefix override (backup
`user.reg.rml-backup`). Source: `steamdeck/install.py`. Tested on a fake Steam layout (SD library, the Deck's real
`user.reg`): install / reinstall (idempotent) / uninstall --purge (user.reg restored) / release download; not yet
run on the Deck itself.

### Community issues (ProtonDB / Steam threads, read 2026-12-05) and our status
| issue | community fix | here |
|---|---|---|
| no audio (Proton ≤ 7) | GE-Proton / `protontricks 70400 directmusic` | audio stream present on Proton 11 (pipewire sink input "recettear") |
| BGM plays once, no loop (stock 9 / 10) | GE-Proton 10 (protonfix: dmime dmloader dmsynth dmusic dsound dswave native, `sound=alsa`, `PULSE_LATENCY_MSEC=60`) | unverified on 11 |
| audio lag / crackle at start | fullscreen in the config tool; prefix wipe | not seen (no listening test) |
| fullscreen crash | start windowed | `winmode=1` default worked; the loader's borderless at 1280×800 |
| config tool `custom.exe` not controller-driven | touchscreen / desktop | Steam shows a chooser (Play / Configuration Tool) on every launch |
| speed at 40 Hz / frame limit | — (no report found) | **found here**; fixed by the loader's pace |

Sources: ProtonDB app 70400; umu-protonfixes `gamefixes-steam/70400.py`; Steam threads
4031347532799758254, 5595176692475899501; PCGamingWiki "Recettear: An Item Shop's Tale".

### Open / human queue
1. Unplug the Deck, game in the shop: `tools/deck/deck power --secs 300` at 60 Hz, then TDP 4 W + 40 Hz →
   absolute battery W (hours = 40 Wh / W).
2. Listen: does the shop BGM loop on Proton Experimental 11 (wait > 80 s)? If not, test GE-Proton9-25 (installed).
3. TDP 3 W in a dungeon (Recette fighting): 60 ticks/s? (`deck lua ping` twice, 10 s apart, with `devserver=47700`).
4. Run `install-steamdeck.py` on the Deck itself once a release with `core/pace.c` exists (0.2.0 lacks it).
