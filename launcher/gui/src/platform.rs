//! Platform glue: the loader DLL embedded in the launcher binary, the launcher's data dir, self-install (a stable
//! copy that a Steam shortcut / menu entry can point at), the Steam shortcut + desktop entry, starting the game.
//!
//! Linux: the game is started through Steam (`steam steam://rungameid/70400`), so Proton, the overlay, play time
//! and cloud behave as usual; the loader is enabled by the per-exe DLL override in the game's prefix
//! (`rml_core::steam`).  Windows: the exe is started directly (Steam adopts it: SteamAppId).

use anyhow::{bail, Context, Result};
use rml_core::gamedir::GameDir;
use rml_core::steam;
use std::collections::BTreeMap;
use std::path::{Path, PathBuf};

/// The loader `d3d8.dll` built into this binary (`RML_EMBED_DLL=…/d3d8.dll` at build time; empty otherwise).
pub const EMBEDDED_DLL: &[u8] = include_bytes!(concat!(env!("OUT_DIR"), "/d3d8.dll"));
/// The Windows launcher build (`RML_EMBED_WINEXE`), installed as the game's custom.exe; empty otherwise.
pub const EMBEDDED_WINEXE: &[u8] = include_bytes!(concat!(env!("OUT_DIR"), "/custom.exe"));
/// Our own Steam library artwork (made for the launcher; no game art).
const ART_GRID: &[u8] = include_bytes!("../assets/steam_grid.png"); // 920×430 (horizontal capsule)
const ART_PORTRAIT: &[u8] = include_bytes!("../assets/steam_portrait.png"); // 600×900
const ART_HERO: &[u8] = include_bytes!("../assets/steam_hero.png"); // 1920×620
const ART_LOGO: &[u8] = include_bytes!("../assets/steam_logo.png");
const ICON: &[u8] = include_bytes!("../assets/icon.png");

pub const SHORTCUT_NAME: &str = "Recettear Mods";
pub const BIN_NAME: &str = if cfg!(windows) { "recettear-launcher.exe" } else { "recettear-launcher" };

/// Per-user data dir: `~/.local/share/recettear-mod-loader` (XDG) / `%LOCALAPPDATA%\recettear-mod-loader`.
pub fn data_dir() -> PathBuf {
    let base = std::env::var_os("LOCALAPPDATA")
        .map(PathBuf::from)
        .or_else(|| std::env::var_os("XDG_DATA_HOME").map(PathBuf::from))
        .or_else(|| std::env::var_os("HOME").map(|h| PathBuf::from(h).join(".local").join("share")))
        .unwrap_or_else(|| PathBuf::from("."));
    base.join("recettear-mod-loader")
}

/// The loader DLL to install: the embedded copy written to the data dir (Linux / Deck build), else `d3d8.dll`
/// beside this exe (the Windows release zip; as the game's custom.exe that is the installed proxy).  The embedded
/// copy wins: a stray `d3d8.dll` beside a downloaded launcher (an older loader in ~/Downloads) must not be
/// installed over the build's own (it happened in the 0.4.0 Deck test).  `None` = this build carries no loader.
pub fn loader_dll() -> Option<PathBuf> {
    if EMBEDDED_DLL.is_empty() {
        return std::env::current_exe().ok().and_then(|p| p.parent().map(|d| d.join("d3d8.dll"))).filter(|p| p.is_file());
    }
    let p = data_dir().join("d3d8.dll");
    if std::fs::read(&p).ok().as_deref() != Some(EMBEDDED_DLL) {
        std::fs::create_dir_all(data_dir()).ok()?;
        let tmp = p.with_extension("dll.tmp");
        std::fs::write(&tmp, EMBEDDED_DLL).ok()?;
        std::fs::rename(&tmp, &p).ok()?;
    }
    Some(p)
}

/// The bytes to install as the game's `custom.exe` (Steam's "Configuration Tool" → our launcher): on Windows
/// this very exe; on Linux the embedded Windows build.  `None` = not available in this build.
pub fn config_tool_bytes() -> Option<Vec<u8>> {
    if cfg!(windows) {
        return std::env::current_exe().ok().and_then(|p| std::fs::read(p).ok());
    }
    (!EMBEDDED_WINEXE.is_empty()).then(|| EMBEDDED_WINEXE.to_vec())
}

/// This process is our launcher started as the game's custom.exe (by Steam's "Configuration Tool" option).
pub fn as_config_tool() -> bool {
    std::env::current_exe().ok().and_then(|p| p.file_name().map(|n| n.eq_ignore_ascii_case("custom.exe"))).unwrap_or(false)
}

/// The game folder when started as its custom.exe.
pub fn own_dir() -> Option<PathBuf> {
    std::env::current_exe().ok().and_then(|p| p.parent().map(Path::to_path_buf))
}

/// Running on Wine / Proton (a Windows build).
#[cfg_attr(not(windows), allow(dead_code))]
pub fn under_wine() -> bool {
    #[cfg(windows)]
    {
        extern "system" {
            fn GetModuleHandleA(n: *const u8) -> *mut std::ffi::c_void;
            fn GetProcAddress(m: *mut std::ffi::c_void, n: *const u8) -> *mut std::ffi::c_void;
        }
        unsafe {
            let nt = GetModuleHandleA(b"ntdll.dll\0".as_ptr());
            return !nt.is_null() && !GetProcAddress(nt, b"wine_get_version\0".as_ptr()).is_null();
        }
    }
    #[allow(unreachable_code)]
    false
}

/// Inside Proton (our exe as custom.exe): set the d3d8 override through Wine's registry API — the same key
/// `steam::set_override` writes into user.reg from outside.
#[cfg(windows)]
fn wine_set_override() -> Result<()> {
    use std::ffi::c_void;
    extern "system" {
        fn RegCreateKeyExA(k: isize, sub: *const u8, r: u32, c: *const u8, o: u32, sam: u32, sa: *const c_void, out: *mut isize, d: *mut u32) -> i32;
        fn RegSetValueExA(k: isize, name: *const u8, r: u32, t: u32, data: *const u8, n: u32) -> i32;
        fn RegCloseKey(k: isize) -> i32;
    }
    const HKCU: isize = 0x8000_0001u32 as i32 as isize;
    let mut k: isize = 0;
    let sub = b"Software\\Wine\\AppDefaults\\recettear.exe\\DllOverrides\0";
    let val = b"native,builtin\0";
    unsafe {
        let r = RegCreateKeyExA(HKCU, sub.as_ptr(), 0, std::ptr::null(), 0, 0x20006 /* KEY_WRITE */, std::ptr::null(), &mut k, std::ptr::null_mut());
        if r != 0 {
            bail!("RegCreateKeyEx {r}");
        }
        let r = RegSetValueExA(k, b"d3d8\0".as_ptr(), 0, 1 /* REG_SZ */, val.as_ptr(), val.len() as u32);
        RegCloseKey(k);
        if r != 0 {
            bail!("RegSetValueEx {r}");
        }
    }
    Ok(())
}

/// The game's own Configuration Tool, kept beside ours (Windows / Proton only: it's a Windows program).
pub fn original_tool(g: &GameDir) -> Option<PathBuf> {
    (cfg!(windows) && g.custom_orig().is_file()).then(|| g.custom_orig())
}

pub fn run_original_tool(g: &GameDir) -> Result<()> {
    let Some(p) = original_tool(g) else { bail!("the original Configuration Tool isn't here") };
    // it must run as custom.exe beside recet.ini: a temporary copy under its own name in the game folder
    let run = g.root.join("rml-original-config.exe");
    std::fs::copy(&p, &run)?;
    std::process::Command::new(&run).current_dir(&g.root).spawn().with_context(|| format!("starting {}", run.display()))?;
    Ok(())
}

/// The installed copy of the launcher (what the Steam shortcut and the menu entry start).
pub fn installed_exe() -> PathBuf {
    data_dir().join(BIN_NAME)
}

/// Whether this process is the installed copy.
pub fn running_installed() -> bool {
    let me = std::env::current_exe().ok().and_then(|p| std::fs::canonicalize(p).ok());
    let inst = std::fs::canonicalize(installed_exe()).ok();
    me.is_some() && me == inst
}

/// Copy this binary to the data dir (replacing an older copy; the running one is never overwritten in place).
pub fn self_install() -> Result<PathBuf> {
    let dst = installed_exe();
    if running_installed() {
        return Ok(dst);
    }
    let me = std::env::current_exe().context("locating this program")?;
    std::fs::create_dir_all(data_dir())?;
    let tmp = dst.with_extension("new");
    std::fs::copy(&me, &tmp).with_context(|| format!("copying to {}", tmp.display()))?;
    #[cfg(unix)]
    {
        use std::os::unix::fs::PermissionsExt;
        std::fs::set_permissions(&tmp, std::fs::Permissions::from_mode(0o755))?;
    }
    std::fs::rename(&tmp, &dst).with_context(|| format!("installing {}", dst.display()))?;
    Ok(dst)
}

/// The icon file (written once to the data dir) for shortcuts / menu entries.
fn icon_path() -> Option<PathBuf> {
    let p = data_dir().join("icon.png");
    if !p.is_file() {
        std::fs::create_dir_all(data_dir()).ok()?;
        std::fs::write(&p, ICON).ok()?;
    }
    Some(p)
}

/// Add / refresh the "Recettear Mods" non-Steam shortcut (with our artwork) for the most recent Steam user.
/// Returns (user dir, appid).  Steam shows it after its next start (on a Deck: back to Game Mode).
pub fn add_steam_shortcut() -> Result<(PathBuf, u32)> {
    let exe = installed_exe();
    if !exe.is_file() {
        bail!("the launcher isn't installed yet ({})", exe.display());
    }
    let Some(user) = steam::user_dirs().into_iter().next() else {
        bail!("no Steam user found (log in to Steam once)");
    };
    let s = steam::Shortcut {
        name: SHORTCUT_NAME.into(),
        exe: exe.clone(),
        start_dir: data_dir(),
        launch_options: "--gamemode".into(),
        icon: icon_path(),
    };
    let art: BTreeMap<&str, &[u8]> =
        [(".png", ART_GRID), ("p.png", ART_PORTRAIT), ("_hero.png", ART_HERO), ("_logo.png", ART_LOGO)].into_iter().collect();
    let id = steam::add_shortcut(&user, &s, &art)?;
    Ok((user, id))
}

/// Whether the shortcut exists for the most recent Steam user.
pub fn has_steam_shortcut() -> bool {
    steam::user_dirs().first().is_some_and(|u| steam::has_shortcut(u, SHORTCUT_NAME))
}

/// A desktop menu entry (Linux: `~/.local/share/applications/recettear-mods.desktop`).
pub fn add_desktop_entry() -> Result<Option<PathBuf>> {
    if cfg!(windows) {
        return Ok(None);
    }
    let Some(home) = std::env::var_os("HOME").map(PathBuf::from) else { return Ok(None) };
    let apps = std::env::var_os("XDG_DATA_HOME").map(PathBuf::from).unwrap_or_else(|| home.join(".local/share")).join("applications");
    std::fs::create_dir_all(&apps)?;
    let p = apps.join("recettear-mods.desktop");
    let icon = icon_path().map(|p| p.display().to_string()).unwrap_or_default();
    std::fs::write(
        &p,
        format!(
            "[Desktop Entry]\nType=Application\nName={SHORTCUT_NAME}\nComment=Recettear Mod Loader: mods, settings, play modded or stock\n\
             Exec=\"{}\"\nIcon={icon}\nTerminal=false\nCategories=Game;\n",
            installed_exe().display()
        ),
    )?;
    Ok(Some(p))
}

/// What a Proton prefix says about the loader (Linux, Steam installs).
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum PrefixState {
    /// Not applicable (Windows, or the game isn't in a Steam library).
    NotSteam,
    /// The game never ran under Proton yet: no prefix to put the override in.
    NoPrefix,
    Off,
    On,
}

pub fn prefix_state(g: &GameDir) -> PrefixState {
    if cfg!(windows) {
        return PrefixState::NotSteam;
    }
    let Some(lib) = steam::library_of(&g.root) else { return PrefixState::NotSteam };
    let reg = steam::AppInstall { dir: g.root.clone(), library: lib }.user_reg(steam::APPID);
    match steam::override_state(&reg) {
        None => PrefixState::NoPrefix,
        Some(true) => PrefixState::On,
        Some(false) => PrefixState::Off,
    }
}

/// Make sure the prefix loads the game folder's d3d8.dll (no-op where it doesn't apply).
pub fn ensure_override(g: &GameDir) -> Result<PrefixState> {
    #[cfg(windows)]
    if under_wine() {
        wine_set_override()?;
        return Ok(PrefixState::On);
    }
    let st = prefix_state(g);
    if st == PrefixState::Off {
        let lib = steam::library_of(&g.root).expect("prefix_state checked");
        steam::set_override(&steam::AppInstall { dir: g.root.clone(), library: lib }.user_reg(steam::APPID), true)?;
        return Ok(PrefixState::On);
    }
    Ok(st)
}

/// Start the game.  Linux + Steam install: through Steam (detached; returns at once).  Otherwise: the exe.
pub fn launch(g: &GameDir, exe_name: &str) -> Result<String> {
    if !cfg!(windows) && steam::library_of(&g.root).is_some() {
        let url = format!("steam://rungameid/{}", steam::APPID);
        // the native client, else Flatpak Steam.  Never xdg-open: without Steam it opens a browser.
        let flatpak = std::env::var_os("HOME").is_some_and(|h| PathBuf::from(h).join(".var/app/com.valvesoftware.Steam").is_dir());
        let mut tries: Vec<(&str, Vec<&str>)> = vec![("steam", vec![url.as_str()])];
        if flatpak {
            tries.push(("flatpak", vec!["run", "com.valvesoftware.Steam", url.as_str()]));
        }
        for (cmd, args) in tries {
            let mut c = std::process::Command::new(cmd);
            c.args(&args).stdin(std::process::Stdio::null()).stdout(std::process::Stdio::null()).stderr(std::process::Stdio::null());
            #[cfg(unix)]
            {
                use std::os::unix::process::CommandExt;
                c.process_group(0); // outlives the launcher (it exits right after in Game Mode)
            }
            if c.spawn().is_ok() {
                return Ok(format!("asked Steam to start Recettear ({cmd})"));
            }
        }
        bail!("Steam wasn't found (no `steam` command, no Flatpak Steam)");
    }
    let exe = g.root.join(exe_name);
    if !exe.is_file() {
        bail!("game exe not found: {}", exe.display());
    }
    std::process::Command::new(&exe)
        .current_dir(&g.root)
        .env("SteamAppId", "70400")
        .env("SteamGameId", "70400")
        .spawn()
        .with_context(|| format!("starting {}", exe.display()))?;
    Ok(format!("started {}", exe.display()))
}

/// The Steam Deck / SteamOS Game Mode session (gamescope).
pub fn in_gamescope() -> bool {
    std::env::var("XDG_CURRENT_DESKTOP").is_ok_and(|v| v.eq_ignore_ascii_case("gamescope"))
        || std::env::var_os("GAMESCOPE_WAYLAND_DISPLAY").is_some()
}

/// The Deck's default loader settings, written when the game has no `rml_loader.cfg` yet (Linux): the screen's
/// size, 16:10, pacing for low refresh rates, power saver.
pub const LINUX_DEFAULT_CFG: &str = "display=borderless\naspect=fill\nvsync=on\npace=auto\npowersave=auto\n";

/// A fresh Windows install (owner 2026-12-07): borderless at the desktop size, widescreen fill (the wide backgrounds
/// show); hd-textures / its pixel-art option come from the mods' own defaults.
pub const WINDOWS_DEFAULT_CFG: &str = "display=borderless\naspect=fill\n";

/// The loader's first settings when the game has none yet (never touches an existing rml_loader.cfg).
pub fn write_default_cfg(g: &GameDir) -> Result<bool> {
    if g.rml_loader_cfg().exists() {
        return Ok(false);
    }
    std::fs::write(g.rml_loader_cfg(), if cfg!(windows) { WINDOWS_DEFAULT_CFG } else { LINUX_DEFAULT_CFG })?;
    Ok(true)
}

/// Setup: the recommended pad buttons (pause on ☰ instead of LB, skills on the pad) when recet.ini still has the
/// game's own; a layout the player set in the original tool is kept.
pub fn recommend_pad(g: &GameDir) -> Result<Option<String>> {
    use rml_core::recetini::{Ini, PadLayout};
    let path = g.root.join("recet.ini");
    let mut ini = Ini::load(&path)?;
    if ini.pad_layout() != PadLayout::Stock {
        return Ok(None);
    }
    ini.set_pad_layout(PadLayout::Recommended);
    ini.save(&path)?;
    Ok(Some("✓ controller: ☰ opens the pause menu, LB / RB / View / L3 / R3 = Skill 1–5 (Game settings to undo)".into()))
}

/// The Proton line for the UI: (text, tested?).  `None` off Linux / before the first Proton start.
pub fn proton_line(g: &GameDir) -> Option<(String, bool)> {
    let lib = steam::library_of(&g.root)?;
    let p = steam::proton_info(&lib, steam::APPID)?;
    let name = p.tool.replace("Proton - ", "Proton ");
    let build = p.build.as_deref().unwrap_or(&p.version);
    Some(if p.tested_series() {
        (format!("{name} ({build}) — tested with the mods"), true)
    } else {
        (
            format!(
                "{name} ({build}) — not tested with the mods (tested: Proton {}).  If something breaks: Play stock, or pick Proton {} in Recettear's Properties → Compatibility",
                steam::TESTED_PROTON, steam::TESTED_PROTON_PIN
            ),
            false,
        )
    })
}

/// Where the user's game is, for Linux / Steam: the app manifest in any library (SD cards too).
pub fn find_steam_game(exe: &str) -> Option<PathBuf> {
    steam::find_app(steam::APPID, exe).map(|a| a.dir)
}

/// Append a line to `<data dir>/launcher.log` (Game Mode has no console: pad devices, launches, setup steps).
pub fn log(line: &str) {
    use std::io::Write;
    let _ = std::fs::create_dir_all(data_dir());
    if let Ok(mut f) = std::fs::OpenOptions::new().create(true).append(true).open(data_dir().join("launcher.log")) {
        let t = std::time::SystemTime::now().duration_since(std::time::UNIX_EPOCH).map(|d| d.as_secs()).unwrap_or(0);
        let _ = writeln!(f, "{t} {line}");
    }
}

pub fn path_str(p: &Path) -> String {
    p.display().to_string()
}
