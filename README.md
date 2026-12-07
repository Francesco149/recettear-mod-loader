# Recettear Mod Loader

Mods for *Recettear: An Item Shop's Tale* (Steam): widescreen, high refresh rate, display settings in the game's own
Options menu, a free camera, first person, a wardrobe for Recette — and the loader + mod API they are built on.

**Website:** [francesco149.github.io/recettear-mod-loader](https://francesco149.github.io/recettear-mod-loader/) — quick
install, the showcase video, every feature with pictures.

> **Early days.** Everything here is tested in scripted runs of the real game and short play sessions, not yet through
> a full playthrough. Reports and opinions are welcome: [issues](https://github.com/Francesco149/recettear-mod-loader/issues).

**Showcase video:** [watch in HQ](https://youtu.be/oPV54cz8YSQ)

https://github.com/user-attachments/assets/9f562947-7665-4b36-99c7-37868a4da214

![The shop at 1920×1080 widescreen and 144 Hz, Recette recoloured by the wardrobe mod, the developer overlay and a mod's dashboard window open](docs/img/overlay-wardrobe-144hz.jpg)

*The real game at 1920×1080 widescreen, presenting at 144 Hz (the game simulates at 60), Recette in the wardrobe
mod's Midnight preset, with the developer overlay (F10) and a mod's dashboard window open.*

## Get it running (Steam install, 2 minutes)

You need Recettear on Steam (English, version 1.108), installed.

1. Download **`recettear-mod-loader-0.2.0.zip`** from the
   [latest release](https://github.com/Francesco149/recettear-mod-loader/releases/latest) and unzip it anywhere
   **outside** the game folder (Desktop is fine).
2. Run **`recettear-launcher.exe`**. It finds your Steam install by itself; if it does not, point it at the folder
   that holds `recettear.exe`. (It is not signed: Windows SmartScreen may ask — *More info* → *Run anyway*.)
3. Open the **Browse** tab and press **Install recommended mods** (or *Install* on the ones you want): `display`,
   `free-camera`, `first-person`, `wardrobe`, `unlock-menu`, `rebalance`, `wide-backgrounds`, `hd-textures`,
   `summoners` ([what each one does, with screenshots](https://github.com/Francesco149/recettear-mods#readme)).
4. Open the **Launch** tab and press **Launch game**. A first install starts borderless at your desktop size with the
   wide backgrounds on (change it in Options → Display Settings or the launcher's Settings). From now on, start the game from the launcher or from Steam as
   usual: the mods stay on.
5. In the game:
   - **Options** (title screen or pause menu) → press **Up** from the first row, then **Left / Right**: the mods'
     pages (Display Settings, First Person, Wardrobe, Rebalance + QoL).
   - In the shop, **Button 4** cycles the cameras: standard → low → Free → First Person.
   - **F10** opens the developer overlay.

Your game exe and your saves are not modified (saves stay ordinary Recettear saves). To switch one mod off, untick
it in the launcher's *Installed* tab; to remove everything, *Launch* tab → **Uninstall proxy**. More: the release's `README.txt`.

**Showcase video:** [watch](https://www.youtube.com/watch?v=Cw2M7eUKftc)
(1 minute: every mod above in the real game).

## Steam Deck / Linux

**Install (once, no typing):** in Desktop Mode, download **`RecettearModLauncher`** from the
[latest release](https://github.com/Francesco149/recettear-mod-loader/releases/latest) and double-click it (allow it to
run). Press **Install Recettear Mods**: it finds the game (SD card too), installs the loader and the mods (Display: 16:10
widescreen on the Deck's 1280×800), tells Proton to load it (no launch options) and adds **Recettear Mods** to your
Steam library. Return to Gaming Mode.

**In Game Mode** open *Recettear Mods* (Non-Steam in your library) — or Recettear's own **Launch Configuration Tool**,
which now opens the same screen: **Play with mods**, **Play stock** (the game exactly as shipped — if something
broke), **Mods** on / off, **Settings**, **Game settings** (the old tool's graphics options), **Update mods**. D-pad +
A / B, or touch.  Installed by default: Display, Wardrobe, Free Camera, First Person, Unlock Menu, Rebalance + QoL
(its balance changes start off), Wide Backgrounds, HD Textures and Fortune Summoners: Elemental Guests (needs your
Fortune Summoners on Steam; off without it).
The choice sticks: Recettear's own tile starts the same way. **Hold L1 while the game starts** for a one-time stock run
without opening anything.

**Proton:** tested on **Proton Experimental 11.0** (build `experimental-11.0-20261203b`, Steam's default for this game
in December 2026). The launcher shows the Proton the game last ran on and warns when it isn't the 11.0 series. If a
future Proton update breaks the mods: *Play stock* still works; then Recettear → Properties → Compatibility → pick
**Proton 11.0-3** (tested too: loader, shop, music loops), and please open an issue.

On Linux desktops the same file runs as the full launcher (menu entry *Recettear Mods*); Konsole users can also run
`RecettearModLauncher --setup`, or the older `curl -L https://raw.githubusercontent.com/Francesco149/recettear-mod-loader/master/steamdeck/install.py | python3 -`.
The loader also keeps the game at full speed below 60 Hz or under Steam's frame limiter (the unmodded game slows down
to the refresh rate: ⅔ speed at 40 Hz) and fixes the music loops Proton breaks. Details, measurements and recommended
settings: [`docs/STEAMDECK.md`](docs/STEAMDECK.md).

## What the loader is

A stability-first native **mod loader + mod API**. It ships as a drop-in **`d3d8.dll`** beside the game exe (the exe
is never modified) and hosts a **LuaJIT** modding runtime and native DLL mods with a **chained hook registry**, a
**main-thread executor**, a modern **graphics layer** (D3D8 → D3D9Ex: any resolution, borderless, VSYNC, render
scale, widescreen, frames interpolated up to the display's refresh rate), an **asset layer** (replace / recolour
textures by game path), **world bindings** (items, shop, customers, calendar, …) and a **native UI kit** so mod pages
look like the game's own menus.

> North star: a bad mod can't crash the game, two mods can't clobber each other, and a cosmetic mod
> can't change the game (proven by lockstep replay). See [`docs/DESIGN.md`](docs/DESIGN.md).

Mods built on it: **[recettear-mods](https://github.com/Francesco149/recettear-mods)**. Writing your own:
[`docs/MOD-FORMAT.md`](docs/MOD-FORMAT.md), [`examples/`](examples/).

## Status

Loader, graphics layer (D3D9, widescreen, render scale, high refresh), native UI kit, camera / asset / world
bindings, launcher and release bundle are built (Steam EN 1.108); HD textures are the remaining planned session.
Build: `nix develop --command make -C core`; run under wine: `tools/rml up R --mods hello`; release:
`tools/release.py`. Sessions: [`docs/SESSIONS.md`](docs/SESSIONS.md).

## Layout

```
core/       the loader: d3d8 proxy, bring-up, graphics layer, hooks, executor, input, assets, Lua, UI
  UPSTREAM.md   provenance of the parts forked from sotes-mod-loader
  gen/          generated symbol table (tools/symgen.py from ../openrecet)
profiles/   per-edition facts
examples/   reference mods
launcher/   package-manager launcher (S12)
tools/      rml (run the real exe under wine / on Windows), symgen, deploy
docs/       DESIGN · ENGINE-MAP · SESSIONS · MOD-FORMAT · TESTING · HANDOFF
```

## Related

- **`../openrecet`** — the C reimplementation of Recettear and the **canonical RE home** for the exe this
  loader targets (decompile, findings, named retail state, rhost). Look there before reversing; record
  new engine facts there.
- **`../sotes-mod-loader`** — the sibling loader for Fortune Summoners; this loader's core is forked from it.

## Legal

Never ships or commits game files. Anything derived from the game (HD textures, recolour masks) is
generated on the user's machine from their own copy.

## License

MIT ([LICENSE](LICENSE)). Bundled third parties: MinHook (BSD-2), d3d8to9 (BSD-2), Dear ImGui (MIT), LuaJIT (MIT),
DejaVu Sans (its own free licence, `launcher/gui/assets/DejaVu-LICENSE.txt`), Comic Relief (OFL 1.1, `core/fonts/`: the
Comic Sans stand-in for painted labels under Wine / Proton). No game files are in this repo; the
screenshot is of the game running under the loader.
