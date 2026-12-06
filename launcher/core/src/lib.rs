//! rml-core — the Recettear mod-loader launcher's engine (plumbing; GUI-free).
//!
//! Modules mirror `launcher/DESIGN.md` "Architecture (modules)". Everything here is pure
//! logic — unit-tested and runnable on Linux — so the eframe GUI (`rml-gui`) can stay a
//! thin layer on top, and the Windows cross-toolchain is only needed for that GUI.
//!
//! | module | DESIGN module | does |
//! |---|---|---|
//! | [`registry`] | registry | parse / validate / merge a source's `registry.json` (the pkg-mgr contract) |
//! | [`verify`]   | install  | sha256 integrity — every download checked against the trusted registry |
//! | [`modconfig`]| config   | parse a mod's `mod.toml [config]` SCHEMA (the generic settings editor) |
//! | [`cfg`]      | gamedir  | the loader's flat `rml_mods.cfg` / `rml_loader.cfg`, byte-compatible |
//! | [`gamedir`]  | gamedir  | locate/validate the install + the `d3d8.dll` proxy install |
//! | [`install`]  | install  | resolve a version's files → download + sha256-verify → place; installed manifest |
//!
//! Still to land (next commits): launching the game detached, and the GUI views that drive all
//! of the above (Installed list with per-mod config, install/update/remove, the proxy + Launch).

pub mod cfg;
pub mod gamedir;
pub mod install;
pub mod launcher_cfg;
pub mod modconfig;
pub mod recetini;
pub mod registry;
pub mod steam;
pub mod verify;
