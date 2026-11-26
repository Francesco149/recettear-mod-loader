# Recettear Mod Loader — agent entry point

Native mod loader (`d3d8.dll` proxy + LuaJIT + native mods) for retail Recettear. Sibling of
`../sotes-mod-loader` (core forked from it) and `../openrecet` (canonical RE home for the same exe).

## Session start
1. `git log -n 5 --oneline`
2. `docs/HANDOFF.md` → `docs/SESSIONS.md` (one session = one focused arc; finish its gate).
3. Engine facts: `docs/ENGINE-MAP.md`, then `../openrecet/docs/findings/` + `tools/drive/vars.json`.
   Reverse nothing that's already there. New engine facts → openrecet findings (pointer here).

## Rules
- Invariants: `docs/DESIGN.md` (1–11). Saves stay vanilla; never ship or commit game data / derived
  assets / save blobs.
- Terse prose (owner policy). Commit in logical units on master. **No GitHub repo / push until the PoC mods work with showcase
  screenshots** (owner 2026-11-26), and then only when asked.
- Hosts: wine on maximus first; cutestation (`RHOST_WIN=win-wifi`) for real-GPU / feel checks (its RAM
  was unstable 2026-11-25 — results provisional until memslammer is clean); lame = GPU for upscaling.
- Human checks: one command to set up + exactly what to look for.
- Subagents: no `model` override unless the owner asks (global rule).
