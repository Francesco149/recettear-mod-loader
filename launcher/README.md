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

## Linux / Steam Deck

- Build (portable, glibc 2.28, the loader DLL embedded → one file):
  `RML_EMBED_DLL=$PWD/build/d3d8.dll nix develop .#launcher --command cargo zigbuild --manifest-path launcher/Cargo.toml -p rml-gui --release --target x86_64-unknown-linux-gnu.2.28`
  → `launcher/target/x86_64-unknown-linux-gnu/release/recettear-launcher` (ship as `RecettearModLauncher`).
- Modes: the downloaded copy opens the one-button **setup** (`--setup` = the same, no window); `--gamemode` (the Steam
  shortcut) or a gamescope session = the controller-first **Game Mode** screen (`gui/src/gamemode.rs`); the installed
  copy from the menu = the full launcher; `--full` forces it.
- Linux pieces: `core/src/steam.rs` (libraries, appmanifest, Proton override, Proton in use, binary `shortcuts.vdf`),
  `gui/src/platform.rs` (embedded DLL, self-install, shortcut + art, `.desktop`, launch via `steam steam://rungameid/70400`),
  `gui/src/pad.rs` (gamepad from `/dev/input`), `<data dir>/launcher.log` (pads, setup, plays).
- Test on maximus without touching the desktop: a private Xvfb + openbox (`nix run nixpkgs#openbox`), a throwaway HOME
  with a fake Steam layout, a stub `steam` on PATH; drive with `xdotool key`.  Details + Deck results: `docs/STEAMDECK.md`.
