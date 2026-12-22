# Recettear Mod Loader — agent entry point

Native mod loader (`d3d8.dll` proxy + LuaJIT + native mods) for retail Recettear. Sibling of
`../sotes-mod-loader` (core forked from it) and `../openrecet` (canonical RE home for the same exe).

## Session start
1. `git log -n 5 --oneline`
2. `docs/HANDOFF.md` → `docs/SESSIONS.md` (one session = one focused arc; finish its gate).
3. Engine facts: `docs/ENGINE-MAP.md`, then `../openrecet/docs/findings/` + `tools/drive/vars.json`.
   Reverse nothing that's already there. New engine facts → openrecet findings (pointer here).

## Session end
- `tools/win_install.py` — refreshes the owner's **"Recettear (modded)"** desktop shortcut on cutestation
  (`C:\rml-play`: separate play copy, own saves; builds, installs d3d8.dll + every `../recettear-mods/mods` mod,
  VERSION.txt; never touches the owner's `rml_loader.cfg` there). Run it after every session that changed the loader
  or a mod; if it refuses (game open), tell the owner.
- Tell the owner what to try with it (one line per new thing).

## Rules
- Invariants: `docs/DESIGN.md` (1–11). Saves stay vanilla; never ship or commit game data / derived
  assets / save blobs.
- **No pictures or video of Fortune Summoners** in either Recettear repo, the site, releases or issues (owner 2026-12-22): the
  crossover (`summoners`) is described in text. The site video = `showcase3.py --no-crossover`.
- Terse prose (owner policy). Commit in logical units on master. Public on GitHub since 2026-11-27
  (`Francesco149/recettear-mod-loader`, MIT); push only when asked.
- Hosts: wine on maximus first; cutestation (`RHOST_WIN=win-wifi`) for real-GPU / feel checks (its RAM: memslammer 2 h clean,
  opensummoners' long tests still failed — assumed fine unless results look odd, owner 2026-11-26); S9 image models (upscale / outpaint) are tested on
  cutestation's RTX 5060 8 GB (owner 2026-11-26), not lame.
- Human checks: one command to set up + exactly what to look for.
- A capability a mod needs lands as reusable core API here (`mod.game.*` / `mod.ui.*`: MOD-FORMAT row, ENGINE-MAP entry,
  test); the mod keeps policy and numbers (owner, 2026-11-27).
- Steam Deck (`ssh deck@steamdeck` / `root@`): `docs/STEAMDECK.md` (workflow, traps, Recettear results) +
  `tools/deck/deck` (shot / key / launch / refresh / tdp / power / lua). The owner may be using it: `deck shot` first.
