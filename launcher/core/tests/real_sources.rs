//! Integration test against the REAL sibling files when they're present (they are in the dev
//! tree: `../recettear-mods` and `examples/config_demo`). Skips gracefully in a bare checkout so it
//! never fails a CI that only has this repo — the unit tests carry the hermetic coverage.

use std::path::PathBuf;

/// Resolve a path relative to this crate (`launcher/core`).
fn rel(p: &str) -> PathBuf {
    PathBuf::from(env!("CARGO_MANIFEST_DIR")).join(p)
}

#[test]
fn parses_the_real_recettear_mods_registry() {
    let path = rel("../../../recettear-mods/registry.json");
    if !path.exists() {
        eprintln!("skip: {} not present", path.display());
        return;
    }
    let reg = rml_core::registry::Registry::from_path(&path).expect("real registry should parse");
    assert_eq!(reg.source.name, "recettear-mods");
    // every listed mod has a mod.toml beside it that parses, with the same id
    for m in &reg.mods {
        let toml = rel(&format!("../../../recettear-mods/mods/{}/mod.toml", m.id));
        let man = rml_core::modconfig::ModManifest::from_path(&toml).expect("listed mod's mod.toml");
        assert_eq!(man.id, m.id);
    }
}

#[test]
fn parses_the_real_display_manifest() {
    let path = rel("../../../recettear-mods/mods/display/mod.toml");
    if !path.exists() {
        eprintln!("skip: {} not present", path.display());
        return;
    }
    let m = rml_core::modconfig::ModManifest::from_path(&path).expect("real display mod.toml");
    assert_eq!(m.id, "display");
    assert!(m.field("fps").is_some(), "display has an `fps` setting");
}

#[test]
fn parses_the_loader_schema() {
    let m = rml_core::modconfig::ModManifest::from_path(&rel("../../loader.toml")).expect("loader.toml");
    assert_eq!(m.id, "loader");
    for k in ["backend", "display", "scale", "vsync", "aspect", "fps", "overlay"] {
        assert!(m.field(k).is_some(), "loader.toml lacks {k}");
    }
}
