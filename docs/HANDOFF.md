# HANDOFF — current checkpoint

Orient: this → [SESSIONS.md](SESSIONS.md) (pick the next session) → [DESIGN.md](DESIGN.md) →
[ENGINE-MAP.md](ENGINE-MAP.md). Engine facts live in `../openrecet` (record new ones there).

## Where we are (2026-11-26, S2 done)

- `nix develop --command make -C core` → `build/d3d8.dll`. Bring-up inside the first `Direct3DCreate8`: edition
  hash, `mod.sym` code hashes (before any patch), lockstep (if `lockstep=1`), call-site redirects on the loop's
  render / sim_a / poll (/ clock), WndProc subclass, Lua, `mods\` scan; mods init when CreateDevice returns.
- Mod API 1.1 (MOD-FORMAT.md ✅ rows): hooks (entry / typed / callsite), on_tick / on_render / on_present,
  `mod.input`, `mod.sym`, `mod.lockstep`, `mod.game.title/save/scene`; native `RmlApi` appended the same.
- `tools/rml`: `up R [--mods a,b] [--save SHA|PATH] [--movie SCEN|PATH] [--record] [--end-at F --dump-at F]`,
  `ping/lua/wait/tap/test/shot/log/down/ls`, `det` (render-only gate), `diffdump`. Runs under
  `/mnt/ephemeral/recettear-mod-loader/` (wine, own prefix + Xvfb per run).
- `../recettear-mods/mods/unlock-menu` — the first real mod (S2 result in SESSIONS.md).
- Both repos local only — **no GitHub repo / push until the PoC mods work with showcase screenshots
  (owner 2026-11-26)**.

## Steam exe on cutestation (done 2026-11-26)

Bring-up verified on the real Steam exe (sha256 `079b5b67…`) with a real GPU: `edition en-1.108 (steam)`,
frame hook armed, hello + a back-buffer shot at frame 600 (title, LOAD GAME row from the owner's save).
How (no human needed): drop `d3d8.dll` + `mods\` into `C:\Program Files (x86)\Steam\steamapps\common\Recettear`,
queue a job in the rhost runner (`C:\orc-rhost\queue\<id>.job.ps1`, interactive session) that starts
`recettear.exe` with `SteamAppId=SteamGameId=70400` set (Steam then adopts it). Plain `steam://rungameid/70400`
or a bare exe launch stops at Steam's launch-option chooser (two launch entries) and needs a click. Remove
our files afterwards. RAM on that box still provisional (memslammer).

## Next: S3 — graphics backend

Per SESSIONS.md S3. Notes from S2:
- `rml det` is the backend's correctness gate too (state must not care which API draws it): it compares mod
  sets today — add a per-side `--cfg` (backend=d3d8 vs d3d9) in S3. Re-calibrate (`rml det --calibrate --also-dump 300,900`) if a new
  environmental slot shows up; heap/COM pointer diffs are already reported apart.
- Present is wrapped in `core/d3d8_wrap.c` (`exec_on_present`, shots); S3 replaces the device side.
- Owner decision still open: unlock-menu option (b) (fresh NG+ / Survival without a source save).
- A Steam-exe / cutestation re-run of hello + unlock-menu is due (recipe above; RAM still provisional).

## S2 notes (reference)
- `on_tick` = sim_a `0x4536cb` post; `on_render` = render `0x4547ab` pre/post; clock `0x47be2f`
  (tick math in `../openrecet/docs/findings/winmain-and-bootstrap.md` "Dispatch order").
- The game pauses its loop on `WM_ACTIVATE` inactive (`0x73dfca0`): `keepactive=1` (or lockstep) hides it.
