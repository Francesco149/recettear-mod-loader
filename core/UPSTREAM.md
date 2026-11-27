# Upstream provenance

Forked from `../sotes-mod-loader` at **`5fb7690`** (2026-11-26) in S1. Game-agnostic fixes flow both ways by
hand; record each sync here.

Global rename in every forked file: `OSS_`→`RML_`, `Oss*`→`Rml*`, `oss_`→`rml_`, `oss_modloader.log`→`rml.log`,
`oss_loader.cfg`→`rml_loader.cfg`, `oss_mods.cfg`→`rml_mods.cfg`, `OSS_DEVSERVER`→`RML_DEVSERVER`.

| file | upstream | changes here |
|---|---|---|
| `mem.c/h`, `hooks.c/h`, `config.c/h`, `game_bindings.c/h` | same name | rename only |
| `crashlog.c/h` | same name | rename + comments (d3d8.dll, rml.log) |
| `rml_mod_api.h` | `oss_mod_api.h` | rename; the early-boot ABI (`OssModEarlyInit`, `OssEarlyApi`) dropped — bring-up is post-decrypt |
| `native_bridge.c/h` | same name | rename; early-boot vtable + `when_text_ready` waiter dropped |
| `devserver.c/h` | same name | `ping` reports `edition_tag()` + `presents` (no `syms.c`) |
| `executor.c/h` | same name | queue / on_frame / deferred inits unchanged; window-subclass bootstrap, flip hook, launcher dismiss, keepactive, DInput kick, ddraw capture **removed**; `exec_bringup()` hooks render `0x4547ab` (code-byte check) from the main thread |
| `lua_host.c/h` | same name | `mod` table trimmed to log/identity/config/mem/game/main/on_frame/hook/edition/packaging/frame/screen; SotES modules (input, title, script, sprites, items, fs/image/maps, ui, sym, res, setup) dropped; `lh_run_setup` dropped |
| `lua/dev.lua` | same name | no `sym` global |
| `embed.S` | same name | dev.lua only |
| `minhook/` | same | unchanged (BSD-2) |
| `loader.c` | `loader.c` | rewritten: d3d8 exports + bring-up at the first `Direct3DCreate8` (no loader thread, no version.def) |
| `d3d8_wrap.c/h`, `../tools/gen_d3d8_fwd.py` | `../openrecet/tools/trace_studio_v3/proxy/` | factory + device wrapper, capture stripped; Present = shots |
| `edition.c/h` | — | new: `.bind` packaging + FNV-1a-64 of live `.text` |
| `../tools/rml.py` | `tools/sml.py` | Recettear assets / exes / saves, `--no-proxy`, `--exe steam`; no `continue` / `play` / `test` yet |

S3 additions (not from sotes): `d3d8to9/` = crosire/d3d8to9 vendored (BSD-2; pin + local patches in
`d3d8to9/PATCHES.md`); `d3d9_shim.c`, `gfx.c`, `overlay.cpp` new (the overlay is a fresh ImGui DX9 + Win32 panel
on the engine thread — sotes' `ui.cpp` snapshot pipeline was DX11 on its own thread and isn't needed here: every
Recettear callback already runs on the render thread).  `tools/gen_d3d8_fwd.py d3d9` generates the shim's
forwarders.

S12: `../launcher/` = sotes' `launcher/` at `d3e641f` (2026-11-27): renames (`sml`→`rml`, `oss_`→`rml_`), the proxy
rewritten for `d3d8.dll` (no `realver.dll`; marker-string identity, `d3d8_chain.dll` for a foreign one), `values`
drop-downs, exe-relative bundled DLL, Steam app id env on launch, smoke `--proxy --launch`, several `--install`.
`../loader.toml` is new (our cfg keys).

Not forked yet: `ui.cpp` + ImGui snapshot pipeline (not needed, see above), `setup.c` first-run setup (S8),
`prof.c`, `syms.c` (S2 brings `symgen.py` from openrecet instead), every `sotes_*` / `voice` / `music` / `resov` /
`dinput_inject` / `ddraw_present` TU (SotES-specific).
