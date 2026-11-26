# HANDOFF — current checkpoint

Orient: this → [SESSIONS.md](SESSIONS.md) (pick the next session) → [DESIGN.md](DESIGN.md) →
[ENGINE-MAP.md](ENGINE-MAP.md). Engine facts live in `../openrecet` (record new ones there).

## Where we are (2026-11-26, S0 done)

- Design locked except the owner decisions in DESIGN.md "Open decisions".
- Facts verified this session: the Steam exe imports `d3d8.dll` directly (entry in SteamStub `.bind`),
  so the proxy loads pre-decrypt → bring-up at `Direct3DCreate8`. No `version.dll` import.
- No code yet. Both repos local only — **no GitHub repo / push until the PoC mods work with showcase
  screenshots (owner 2026-11-26)**.
- HD textures (S9) = a tradeoff study first: user-side optional preprocessor we can realistically ship vs a
  runtime upscale shader vs hybrid (SESSIONS.md S9).

## Next: S1 — loader boots

1. Fork the game-agnostic sotes core at its current commit (`../sotes-mod-loader` `5fb7690`): `loader.c`
   (minus version.def forwarding), `lua_host.c`, `mem.c`, `hooks.c`, `executor.c`, `crashlog.c`,
   `config.c`, `native_bridge.c`, `devserver.c`, `ui.cpp` (snapshot pipeline), `minhook/`, the flake's
   mingw32 + LuaJIT parts. Record the commit + per-file changes in `core/UPSTREAM.md`.
2. `d3d8.dll` export `Direct3DCreate8` (+ the other d3d8 exports forwarded to the system DLL loaded by full
   path); passthrough wrapper from `../openrecet/tools/trace_studio_v3/proxy/` (generated forwarders).
3. Bring-up in the first `Direct3DCreate8`: edition hash, log, Lua, mods scan, WndProc subclass.
4. `tools/rml` modelled on `../sotes-mod-loader/tools/sml` (wine prefix per run; game data from
   `/mnt/ephemeral/openrecet/staged_retail/` = unpacked exe, Steam exe at
   `/mnt/ephemeral/Steam/steamapps/common/Recettear/`).
5. Gate (SESSIONS.md S1).
