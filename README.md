# Recettear Mod Loader

A stability-first native **mod loader + mod API** for *Recettear: An Item Shop's Tale* (Steam). Ships as a
drop-in **`d3d8.dll`** beside the game exe (the exe is never modified). It hosts a **LuaJIT** modding
runtime and native DLL mods with a **chained hook registry**, a **main-thread executor**, a modern
**graphics layer** (D3D8 → D3D9Ex: any resolution, borderless, VSYNC, render scale, widescreen, HD texture
replacement), an **asset layer** (replace / recolour textures by game path), and a **native UI kit** so mod
pages look like the game's own menus.

> North star: a bad mod can't crash the game, two mods can't clobber each other, and a cosmetic mod
> can't change the game (proven by lockstep replay). See [`docs/DESIGN.md`](docs/DESIGN.md).

Mods built on it: **[recettear-mods](../recettear-mods)** (unlock-menu, display, free camera, first
person, wardrobe, HD textures).

## Install (players)

Unzip the release, run `recettear-launcher.exe`: it finds the Steam install, installs mods from the registry
(Browse), puts the loader beside the game exe and starts the game (Launch). The game exe and your saves are not
modified; "Uninstall proxy" removes the loader. Details: the release's `README.txt`.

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
