//! The game install directory: locating/validating it, the on-disk paths the loader reads
//! (`mods\`, `rml_loader.cfg`, `rml_mods.cfg`, the log), and the loader **proxy** install.
//!
//! Proxy model: the loader ships as a drop-in `d3d8.dll` (the game imports d3d8; the exe is never
//! modified) and loads the system d3d8 / d3d9 itself, so nothing else is needed beside it.
//!   - **install** — put our `d3d8.dll` in the game dir. A *foreign* `d3d8.dll` already there
//!     (dgVoodoo, another wrapper) is moved to `d3d8_chain.dll` first.
//!   - **uninstall** — delete ours, move `d3d8_chain.dll` back.
//!
//! Plain file moves / copies: unit-tested on Linux against temp dirs. A loader DLL of any build is
//! recognised by a marker string; the bundled build by a byte (sha256) match.

use anyhow::{bail, Context, Result};
use std::path::{Path, PathBuf};

/// A game install directory + the loader-relevant paths within it.
#[derive(Debug, Clone)]
pub struct GameDir {
    pub root: PathBuf,
}

impl GameDir {
    pub fn new(root: impl Into<PathBuf>) -> Self {
        Self { root: root.into() }
    }

    pub fn exists(&self) -> bool {
        self.root.is_dir()
    }

    /// Whether the given game exe is present (the basic "is this the right folder?" check).
    pub fn has_exe(&self, exe_name: &str) -> bool {
        self.root.join(exe_name).is_file()
    }

    /// Search common install locations for a dir containing one of `exes` (tried in order per
    /// location). Returns the matching dir + the exe name found. Order: the dev scratch copy, then
    /// every Steam library's `steamapps/common/*`. Used to pre-fill the game dir on first launch.
    pub fn autodetect(exes: &[&str]) -> Option<(GameDir, String)> {
        for dir in Self::candidate_dirs() {
            for exe in exes {
                if dir.join(exe).is_file() {
                    return Some((GameDir::new(dir), (*exe).to_owned()));
                }
            }
        }
        None
    }

    /// Candidate game dirs to probe, in priority order.
    fn candidate_dirs() -> Vec<PathBuf> {
        let mut dirs = vec![PathBuf::from(r"C:\rml-play")]; // the dev play copy
        for lib in steam_libraries() {
            if let Ok(rd) = std::fs::read_dir(lib.join("steamapps").join("common")) {
                dirs.extend(rd.flatten().map(|e| e.path()).filter(|p| p.is_dir()));
            }
        }
        dirs
    }

    pub fn d3d8_dll(&self) -> PathBuf {
        self.root.join("d3d8.dll")
    }
    /// The loader parked by stock mode.
    pub fn parked_dll(&self) -> PathBuf {
        self.root.join("d3d8.dll.rml-off")
    }
    /// Where a foreign `d3d8.dll` is kept while the loader is installed (`chain=d3d8_chain.dll` with
    /// `backend=d3d8` in `rml_loader.cfg` runs it under the loader).
    pub fn chain_dll(&self) -> PathBuf {
        self.root.join("d3d8_chain.dll")
    }
    pub fn mods_dir(&self) -> PathBuf {
        self.root.join("mods")
    }
    pub fn rml_loader_cfg(&self) -> PathBuf {
        self.root.join("rml_loader.cfg")
    }
    pub fn rml_mods_cfg(&self) -> PathBuf {
        self.root.join("rml_mods.cfg")
    }
    pub fn log_path(&self) -> PathBuf {
        self.root.join("rml.log")
    }

    /// Resolve a registry `dest` (a path RELATIVE to the game dir, `/` or `\` separated) to an
    /// absolute path under the game dir. `None` if it isn't a safe relative path (empty, absolute,
    /// drive/UNC, or containing `..`) — an install must never write outside the game dir.
    pub fn resolve_dest(&self, rel: &str) -> Option<PathBuf> {
        if rel.is_empty() || rel.starts_with('/') || rel.starts_with('\\') || rel.contains(':') {
            return None;
        }
        let mut p = self.root.clone();
        for comp in rel.split(['/', '\\']) {
            match comp {
                "" | "." => continue,
                ".." => return None,
                c => p.push(c),
            }
        }
        Some(p)
    }
}

/// The state of the loader proxy in a game dir.
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum ProxyState {
    /// No `d3d8.dll` — the loader is absent (the game loads the system d3d8).
    NotInstalled,
    /// The bundled loader `d3d8.dll`, byte for byte — healthy.
    Installed,
    /// A loader `d3d8.dll` of another build (it carries the loader's marker) — install refreshes it.
    Outdated,
    /// A `d3d8.dll` that isn't the loader (dgVoodoo, another wrapper) — install moves it to
    /// `d3d8_chain.dll`; uninstall puts it back.
    Foreign,
    /// Stock mode: the loader is parked as `d3d8.dll.rml-off` (the game starts without it); `set_stock(false)`
    /// puts it back.
    Disabled,
}

/// Installs / refreshes / removes the loader proxy in a game dir.
pub struct ProxyInstaller {
    /// Our built `d3d8.dll` (the proxy to drop in).
    pub loader_dll: PathBuf,
}

/// Every loader build carries this string (its cfg file name): how an older build is told from a foreign DLL.
const LOADER_MARKER: &[u8] = b"rml_loader.cfg";

impl ProxyInstaller {
    pub fn new(loader_dll: impl Into<PathBuf>) -> Self {
        Self { loader_dll: loader_dll.into() }
    }

    fn same_bytes(&self, path: &Path) -> Result<bool> {
        let a = crate::verify::sha256_hex_file(path)
            .with_context(|| format!("hashing {}", path.display()))?;
        let b = crate::verify::sha256_hex_file(&self.loader_dll)
            .with_context(|| format!("hashing loader {}", self.loader_dll.display()))?;
        Ok(a == b)
    }

    fn has_marker(path: &Path) -> Result<bool> {
        let bytes = std::fs::read(path).with_context(|| format!("reading {}", path.display()))?;
        Ok(bytes.windows(LOADER_MARKER.len()).any(|w| w == LOADER_MARKER))
    }

    pub fn detect(&self, g: &GameDir) -> Result<ProxyState> {
        let d = g.d3d8_dll();
        let parked = g.parked_dll().is_file();
        if !d.exists() {
            return Ok(if parked { ProxyState::Disabled } else { ProxyState::NotInstalled });
        }
        if parked && !Self::has_marker(&d)? {
            return Ok(ProxyState::Disabled);
        }
        if self.loader_dll.is_file() && self.same_bytes(&d)? {
            return Ok(ProxyState::Installed);
        }
        Ok(if Self::has_marker(&d)? { ProxyState::Outdated } else { ProxyState::Foreign })
    }

    /// Idempotent install / refresh. Returns the resulting state (`Installed` on success).
    pub fn install(&self, g: &GameDir) -> Result<ProxyState> {
        if !g.exists() {
            bail!("game dir does not exist: {}", g.root.display());
        }
        if !self.loader_dll.is_file() {
            bail!("loader d3d8.dll not found: {}", self.loader_dll.display());
        }
        let d = g.d3d8_dll();
        self.set_stock(g, false)?; // an install / refresh leaves stock mode
        if self.detect(g)? == ProxyState::Foreign {
            let c = g.chain_dll();
            if c.exists() {
                bail!("a foreign d3d8.dll is present and {} already exists — remove one of them", c.display());
            }
            std::fs::rename(&d, &c).with_context(|| format!("moving {} -> {}", d.display(), c.display()))?;
        }
        std::fs::copy(&self.loader_dll, &d).with_context(|| format!("writing proxy {}", d.display()))?;
        let st = self.detect(g)?;
        if st != ProxyState::Installed {
            bail!("proxy install did not reach Installed (got {st:?})");
        }
        Ok(st)
    }

    /// Stock mode on: park the loader as `d3d8.dll.rml-off` (and put a moved-aside foreign `d3d8.dll` back, so
    /// the game is exactly as before the loader).  Off: the reverse.  Idempotent; mods and settings stay.
    pub fn set_stock(&self, g: &GameDir, stock: bool) -> Result<()> {
        let (d, p, c) = (g.d3d8_dll(), g.parked_dll(), g.chain_dll());
        if stock {
            if d.exists() && Self::has_marker(&d)? {
                std::fs::rename(&d, &p).with_context(|| format!("parking {}", d.display()))?;
            }
            if c.exists() && !d.exists() {
                std::fs::rename(&c, &d).with_context(|| format!("restoring {}", c.display()))?;
            }
        } else if p.exists() {
            if d.exists() && !Self::has_marker(&d)? {
                if c.exists() {
                    bail!("a foreign d3d8.dll is present and {} already exists — remove one of them", c.display());
                }
                std::fs::rename(&d, &c).with_context(|| format!("moving {} aside", d.display()))?;
            }
            std::fs::rename(&p, &d).with_context(|| format!("restoring {}", p.display()))?;
        }
        Ok(())
    }

    /// Remove the proxy: delete a loader `d3d8.dll` (any build) and put a moved-aside foreign one back.
    /// Idempotent; a foreign `d3d8.dll` is left untouched. Mods, cfg files and saves stay.
    pub fn uninstall(&self, g: &GameDir) -> Result<()> {
        let d = g.d3d8_dll();
        let c = g.chain_dll();
        if d.exists() && Self::has_marker(&d)? {
            std::fs::remove_file(&d).with_context(|| format!("removing {}", d.display()))?;
        }
        let _ = std::fs::remove_file(g.parked_dll());
        if c.exists() && !d.exists() {
            std::fs::rename(&c, &d).with_context(|| format!("restoring {} -> {}", c.display(), d.display()))?;
        }
        Ok(())
    }
}

/// Steam library roots (the default install + any in `libraryfolders.vdf`), de-duplicated.
fn steam_libraries() -> Vec<PathBuf> {
    let mut steam_roots: Vec<PathBuf> = ["ProgramFiles(x86)", "ProgramFiles"]
        .iter()
        .filter_map(|e| std::env::var_os(e))
        .map(|pf| PathBuf::from(pf).join("Steam"))
        .collect();
    steam_roots.push(PathBuf::from(r"C:\Program Files (x86)\Steam"));

    let mut libs = Vec::new();
    for steam in steam_roots {
        if steam.is_dir() {
            libs.push(steam.clone());
        }
        if let Ok(vdf) = std::fs::read_to_string(steam.join("steamapps").join("libraryfolders.vdf")) {
            libs.extend(parse_vdf_paths(&vdf).into_iter().map(PathBuf::from));
        }
    }
    libs.sort();
    libs.dedup();
    libs
}

/// Extract `"path"` values from a Steam `libraryfolders.vdf` (lines like `"path"  "D:\\SteamLibrary"`).
/// VDF escapes backslashes as `\\`, unescaped back to `\`.
fn parse_vdf_paths(vdf: &str) -> Vec<String> {
    vdf.lines()
        .filter_map(|line| {
            let rest = line.trim().strip_prefix("\"path\"")?;
            let after = &rest[rest.find('"')? + 1..];
            Some(after[..after.find('"')?].replace("\\\\", "\\"))
        })
        .collect()
}

#[cfg(test)]
mod tests {
    use super::*;
    use std::fs;

    // Fake "DLL" contents so identity + backup can be asserted by bytes.
    const LOADER: &[u8] = b"OUR-LOADER rml_loader.cfg build 2";
    const OLD_LOADER: &[u8] = b"OUR-LOADER rml_loader.cfg build 1";
    const FOREIGN: &[u8] = b"SOMEONE-ELSE-d3d8.dll";

    fn fixture() -> (tempfile::TempDir, GameDir, ProxyInstaller) {
        let tmp = tempfile::tempdir().unwrap();
        let game = tmp.path().join("game");
        fs::create_dir(&game).unwrap();
        let loader = tmp.path().join("loader_d3d8.dll");
        fs::write(&loader, LOADER).unwrap();
        (tmp, GameDir::new(game), ProxyInstaller::new(loader))
    }

    #[test]
    fn stock_mode_parks_and_restores() {
        let (_t, g, pi) = fixture();
        pi.install(&g).unwrap();
        pi.set_stock(&g, true).unwrap();
        assert!(!g.d3d8_dll().exists());
        assert_eq!(pi.detect(&g).unwrap(), ProxyState::Disabled);
        pi.set_stock(&g, true).unwrap(); // idempotent
        pi.set_stock(&g, false).unwrap();
        assert_eq!(pi.detect(&g).unwrap(), ProxyState::Installed);
        // with a foreign dll: stock = the foreign one back in place
        fs::write(g.d3d8_dll(), FOREIGN).unwrap();
        pi.install(&g).unwrap();
        pi.set_stock(&g, true).unwrap();
        assert_eq!(fs::read(g.d3d8_dll()).unwrap(), FOREIGN);
        assert_eq!(pi.detect(&g).unwrap(), ProxyState::Disabled);
        pi.set_stock(&g, false).unwrap();
        assert_eq!(fs::read(g.chain_dll()).unwrap(), FOREIGN);
        assert_eq!(pi.detect(&g).unwrap(), ProxyState::Installed);
        // install leaves stock mode; uninstall clears the parked copy
        pi.set_stock(&g, true).unwrap();
        assert_eq!(pi.install(&g).unwrap(), ProxyState::Installed);
        pi.set_stock(&g, true).unwrap();
        pi.uninstall(&g).unwrap();
        assert!(!g.parked_dll().exists());
        assert_eq!(fs::read(g.d3d8_dll()).unwrap(), FOREIGN);
    }

    #[test]
    fn install_from_clean_dir() {
        let (_t, g, pi) = fixture();
        assert_eq!(pi.detect(&g).unwrap(), ProxyState::NotInstalled);
        assert_eq!(pi.install(&g).unwrap(), ProxyState::Installed);
        assert_eq!(fs::read(g.d3d8_dll()).unwrap(), LOADER);
        assert!(!g.chain_dll().exists());
        assert_eq!(pi.install(&g).unwrap(), ProxyState::Installed); // idempotent
        pi.uninstall(&g).unwrap();
        assert_eq!(pi.detect(&g).unwrap(), ProxyState::NotInstalled);
    }

    #[test]
    fn an_older_loader_build_is_refreshed_not_chained() {
        let (_t, g, pi) = fixture();
        fs::write(g.d3d8_dll(), OLD_LOADER).unwrap();
        assert_eq!(pi.detect(&g).unwrap(), ProxyState::Outdated);
        assert_eq!(pi.install(&g).unwrap(), ProxyState::Installed);
        assert_eq!(fs::read(g.d3d8_dll()).unwrap(), LOADER);
        assert!(!g.chain_dll().exists());
    }

    #[test]
    fn foreign_d3d8_is_moved_aside_then_restored() {
        let (_t, g, pi) = fixture();
        fs::write(g.d3d8_dll(), FOREIGN).unwrap();
        assert_eq!(pi.detect(&g).unwrap(), ProxyState::Foreign);
        assert_eq!(pi.install(&g).unwrap(), ProxyState::Installed);
        assert_eq!(fs::read(g.chain_dll()).unwrap(), FOREIGN);
        pi.uninstall(&g).unwrap();
        assert_eq!(fs::read(g.d3d8_dll()).unwrap(), FOREIGN);
        assert!(!g.chain_dll().exists());
        pi.uninstall(&g).unwrap(); // a foreign DLL is left alone
        assert_eq!(fs::read(g.d3d8_dll()).unwrap(), FOREIGN);
    }

    #[test]
    fn install_without_loader_dll_errors() {
        let (_t, g, _) = fixture();
        let pi = ProxyInstaller::new("/nonexistent/d3d8.dll");
        assert!(pi.install(&g).is_err());
    }

    #[test]
    fn parses_steam_library_paths_from_vdf() {
        let vdf = r#"
"libraryfolders"
{
    "0"
    {
        "path"		"C:\\Program Files (x86)\\Steam"
        "label"		""
    }
    "1"
    {
        "path"		"D:\\SteamLibrary"
    }
}
"#;
        assert_eq!(
            parse_vdf_paths(vdf),
            vec![
                r"C:\Program Files (x86)\Steam".to_string(),
                r"D:\SteamLibrary".to_string()
            ]
        );
        assert!(parse_vdf_paths("no paths here").is_empty());
    }

    #[test]
    fn resolve_dest_stays_inside_game_dir() {
        let g = GameDir::new("/games/recettear");
        assert_eq!(
            g.resolve_dest("mods/autoload/init.lua").unwrap(),
            PathBuf::from("/games/recettear/mods/autoload/init.lua")
        );
        assert_eq!(
            g.resolve_dest("mods\\x\\a.dll").unwrap(),
            PathBuf::from("/games/recettear/mods/x/a.dll")
        );
        assert!(g.resolve_dest("../escape").is_none());
        assert!(g.resolve_dest("/abs").is_none());
        assert!(g.resolve_dest("C:\\win").is_none());
        assert!(g.resolve_dest("").is_none());
    }
}
