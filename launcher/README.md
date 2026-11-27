# launcher/ — the package-manager launcher (S12)

One Windows exe (Rust + egui) that finds the game, installs / updates / removes mods from registries
(`../recettear-mods/registry.json` by default; every file sha256-pinned), edits mod settings (`mod.toml [config]` →
`rml_mods.cfg`) and the loader's own (`../loader.toml` → `rml_loader.cfg`), puts the loader (`d3d8.dll`) beside the
game exe and starts the game. Forked from `../sotes-mod-loader/launcher`; design: [DESIGN.md](DESIGN.md).

- `core/` = `rml-core`: registry, verify, mod config schema, cfg files, game dir + proxy, install. Host tests:
  `nix develop .#launcher --command cargo test --manifest-path launcher/Cargo.toml`
- `gui/` = `rml-gui` → `recettear-launcher.exe`:
  `nix develop .#launcher --command cargo build --manifest-path launcher/Cargo.toml -p rml-gui --release --target x86_64-pc-windows-gnu`
- Release bundle (launcher + `d3d8.dll` + licences): `tools/release.py` → `build/dist/`.
- The whole flow on a clean game copy on cutestation: `tools/win_launcher.py TAG` (`--smoke` mode: `--game DIR
  --registry URL --install a,b --proxy --launch`, report on stdout).

Proxy: the bundled `d3d8.dll` (beside the launcher exe) is copied into the game dir. A loader DLL of another build
(marker string) is refreshed; a foreign `d3d8.dll` is moved to `d3d8_chain.dll` and put back on uninstall.
Installed: a checkbox per mod = `rml.enabled.<id>` in `rml_mods.cfg` (off = installed, not loaded).
String settings may list `values = ["a", "b"]` → a drop-down.
