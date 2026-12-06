// Embeds the loader DLL into the launcher binary when RML_EMBED_DLL points at a built d3d8.dll (the Linux /
// Steam Deck release: one file to download).  Without it the slot is empty and the launcher uses the d3d8.dll
// beside its exe (the Windows release zip) — see src/platform.rs.
use std::path::PathBuf;

fn main() {
    println!("cargo:rerun-if-env-changed=RML_EMBED_DLL");
    let out = PathBuf::from(std::env::var("OUT_DIR").unwrap()).join("d3d8.dll");
    match std::env::var("RML_EMBED_DLL") {
        Ok(p) if !p.is_empty() => {
            println!("cargo:rerun-if-changed={p}");
            let b = std::fs::read(&p).unwrap_or_else(|e| panic!("RML_EMBED_DLL={p}: {e}"));
            assert!(b.windows(14).any(|w| w == b"rml_loader.cfg"), "RML_EMBED_DLL={p} is not a loader build");
            std::fs::write(&out, b).unwrap();
        }
        _ => std::fs::write(&out, b"").unwrap(),
    }
    // RML_EMBED_WINEXE: the Windows launcher build, written into the game folder as custom.exe (Steam's
    // "Configuration Tool" launch option then opens our launcher under Proton).
    println!("cargo:rerun-if-env-changed=RML_EMBED_WINEXE");
    let out = PathBuf::from(std::env::var("OUT_DIR").unwrap()).join("custom.exe");
    match std::env::var("RML_EMBED_WINEXE") {
        Ok(p) if !p.is_empty() => {
            println!("cargo:rerun-if-changed={p}");
            let b = std::fs::read(&p).unwrap_or_else(|e| panic!("RML_EMBED_WINEXE={p}: {e}"));
            assert!(b.starts_with(b"MZ"), "RML_EMBED_WINEXE={p} is not a Windows exe");
            std::fs::write(&out, b).unwrap();
        }
        _ => std::fs::write(&out, b"").unwrap(),
    }
}
