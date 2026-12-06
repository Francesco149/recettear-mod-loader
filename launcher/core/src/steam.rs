//! Steam integration: libraries, the game's app folder, Proton's per-exe DLL override, the "is the game running"
//! check, and non-Steam shortcuts (`userdata/<id>/config/shortcuts.vdf`, binary KeyValues).
//!
//! Linux (Steam Deck / desktop): Proton loads the game folder's `d3d8.dll` only with a per-exe override in the
//! game's prefix (`compatdata/<appid>/pfx/user.reg`, `[Software\\Wine\\AppDefaults\\recettear.exe\\DllOverrides]`
//! `"d3d8"="native,builtin"` — the form Proton ships for other games).  The prefix exists after the first launch;
//! wineserver rewrites `user.reg` while the game runs, so edit it with the game closed.  Same logic as
//! `steamdeck/install.py` (tested on the Deck).

use anyhow::{bail, Context, Result};
use std::collections::BTreeMap;
use std::path::{Path, PathBuf};

pub const APPID: u32 = 70400;
pub const REG_KEY: &str = r"[Software\\Wine\\AppDefaults\\recettear.exe\\DllOverrides]";
pub const REG_VAL: &str = r#""d3d8"="native,builtin""#;

// ── libraries ──────────────────────────────────────────────────────────────────────────────────────────────

/// Steam client roots on this machine (existing dirs, symlinks resolved, de-duplicated).
pub fn steam_roots() -> Vec<PathBuf> {
    let mut cands: Vec<PathBuf> = Vec::new();
    if cfg!(windows) {
        cands.extend(
            ["ProgramFiles(x86)", "ProgramFiles"].iter().filter_map(|e| std::env::var_os(e)).map(|pf| PathBuf::from(pf).join("Steam")),
        );
        cands.push(PathBuf::from(r"C:\Program Files (x86)\Steam"));
    } else if let Some(home) = std::env::var_os("HOME").map(PathBuf::from) {
        for rel in [".local/share/Steam", ".steam/steam", ".steam/root", ".var/app/com.valvesoftware.Steam/.local/share/Steam"] {
            cands.push(home.join(rel));
        }
    }
    let mut out: Vec<PathBuf> = Vec::new();
    for c in cands {
        if let Ok(r) = std::fs::canonicalize(&c) {
            if r.is_dir() && !out.contains(&r) {
                out.push(r);
            }
        }
    }
    out
}

/// Every Steam library (a dir holding `steamapps/`): the roots + `libraryfolders.vdf` entries (SD cards, other drives).
pub fn libraries() -> Vec<PathBuf> {
    let mut libs = Vec::new();
    for root in steam_roots() {
        libs.push(root.clone());
        if let Ok(vdf) = std::fs::read_to_string(root.join("steamapps").join("libraryfolders.vdf")) {
            libs.extend(vdf_values(&vdf, "path").into_iter().map(PathBuf::from));
        }
    }
    let mut out: Vec<PathBuf> = Vec::new();
    for l in libs {
        let r = std::fs::canonicalize(&l).unwrap_or(l);
        if r.join("steamapps").is_dir() && !out.contains(&r) {
            out.push(r);
        }
    }
    out
}

/// The values of every `"key" "value"` line in a text VDF (`\\` unescaped).
pub fn vdf_values(vdf: &str, key: &str) -> Vec<String> {
    let pat = format!("\"{key}\"");
    vdf.lines()
        .filter_map(|line| {
            let rest = line.trim().strip_prefix(&pat)?;
            let after = &rest[rest.find('"')? + 1..];
            Some(after[..after.find('"')?].replace("\\\\", "\\"))
        })
        .collect()
}

/// A Steam app's install: its folder and the library it is in.
#[derive(Debug, Clone, PartialEq, Eq)]
pub struct AppInstall {
    pub dir: PathBuf,
    pub library: PathBuf,
}

impl AppInstall {
    /// The app's Proton prefix registry (Linux); may not exist yet (the game never ran).
    pub fn user_reg(&self, appid: u32) -> PathBuf {
        self.library.join("steamapps").join("compatdata").join(appid.to_string()).join("pfx").join("user.reg")
    }
}

/// Find an installed app through its `appmanifest_<appid>.acf` in any library; the folder must hold `exe`.
pub fn find_app(appid: u32, exe: &str) -> Option<AppInstall> {
    find_app_in(&libraries(), appid, exe)
}

pub fn find_app_in(libs: &[PathBuf], appid: u32, exe: &str) -> Option<AppInstall> {
    for lib in libs {
        let acf = lib.join("steamapps").join(format!("appmanifest_{appid}.acf"));
        let Ok(text) = std::fs::read_to_string(&acf) else { continue };
        let installdir = vdf_values(&text, "installdir").into_iter().next().unwrap_or_else(|| "Recettear".into());
        let dir = lib.join("steamapps").join("common").join(installdir);
        if dir.join(exe).is_file() {
            return Some(AppInstall { dir, library: lib.clone() });
        }
    }
    None
}

/// The Steam library a game folder sits in (`<lib>/steamapps/common/<game>`), if it does.
pub fn library_of(game_dir: &Path) -> Option<PathBuf> {
    let common = game_dir.parent()?;
    let steamapps = common.parent()?;
    (common.file_name()? == "common" && steamapps.file_name()? == "steamapps").then(|| steamapps.parent().map(Path::to_path_buf))?
}

// ── Proton DLL override ───────────────────────────────────────────────────────────────────────────────────────

/// Whether `user.reg` text carries our d3d8 override (native first).
pub fn reg_has_override(text: &str) -> bool {
    let lines: Vec<&str> = text.lines().collect();
    for (i, l) in lines.iter().enumerate() {
        if l.starts_with(REG_KEY) {
            for m in &lines[i + 1..] {
                if m.starts_with('[') {
                    break;
                }
                if m.trim().to_ascii_lowercase().starts_with("\"d3d8\"=") {
                    return m.to_ascii_lowercase().contains("native");
                }
            }
        }
    }
    false
}

/// `user.reg` text with the override set (`on`) or removed (the key dropped when it held only ours).
pub fn reg_with_override(text: &str, on: bool) -> String {
    let lines: Vec<&str> = text.lines().collect();
    let mut out: Vec<String> = Vec::new();
    let mut found = false;
    let mut i = 0;
    while i < lines.len() {
        let l = lines[i];
        if l.starts_with(REG_KEY) {
            found = true;
            let mut block: Vec<String> = vec![l.to_owned()];
            i += 1;
            while i < lines.len() && !lines[i].starts_with('[') {
                if !lines[i].trim().to_ascii_lowercase().starts_with("\"d3d8\"=") {
                    block.push(lines[i].to_owned());
                }
                i += 1;
            }
            if on {
                let hdr: Vec<String> = block.iter().filter(|x| x.starts_with('[') || x.starts_with('#')).cloned().collect();
                let rest: Vec<String> =
                    block.iter().filter(|x| !(x.starts_with('[') || x.starts_with('#')) && !x.trim().is_empty()).cloned().collect();
                block = hdr;
                block.push(REG_VAL.to_owned());
                block.extend(rest);
                block.push(String::new());
            } else {
                let rest = block[1..].iter().any(|x| !x.trim().is_empty() && !x.starts_with('#'));
                if !rest {
                    block.clear();
                } else if block.last().is_some_and(|x| !x.trim().is_empty()) {
                    block.push(String::new());
                }
            }
            out.extend(block);
            continue;
        }
        out.push(l.to_owned());
        i += 1;
    }
    if on && !found {
        if out.last().is_some_and(|x| !x.trim().is_empty()) {
            out.push(String::new());
        }
        out.push(format!("{REG_KEY} 0"));
        out.push(REG_VAL.to_owned());
        out.push(String::new());
    }
    let mut s = out.join("\n");
    if out.last().map_or(true, |x| !x.is_empty()) {
        s.push('\n');
    }
    s
}

/// The prefix's override state: `None` = no prefix yet (start the game once from Steam).
pub fn override_state(user_reg: &Path) -> Option<bool> {
    std::fs::read_to_string(user_reg).ok().map(|t| reg_has_override(&t))
}

/// Set / remove the override in a prefix's `user.reg` (a one-time `user.reg.rml-backup` first; atomic replace).
/// The game must be closed (wineserver rewrites the file).  Returns whether the file changed.
pub fn set_override(user_reg: &Path, on: bool) -> Result<bool> {
    let text = std::fs::read_to_string(user_reg).with_context(|| format!("reading {}", user_reg.display()))?;
    if reg_has_override(&text) == on {
        return Ok(false);
    }
    if game_running() {
        bail!("Recettear is running — close it first (Proton rewrites the prefix while the game runs)");
    }
    let bak = user_reg.with_extension("reg.rml-backup");
    if !bak.exists() {
        std::fs::copy(user_reg, &bak).with_context(|| format!("backing up to {}", bak.display()))?;
    }
    let tmp = user_reg.with_extension("reg.rml-tmp");
    std::fs::write(&tmp, reg_with_override(&text, on)).with_context(|| format!("writing {}", tmp.display()))?;
    std::fs::rename(&tmp, user_reg).with_context(|| format!("replacing {}", user_reg.display()))?;
    Ok(true)
}

/// A process whose argument ends in `recettear.exe` (Proton's `…/recettear.exe`, Wine's `S:\…\recettear.exe`).
/// Linux only (`/proc`); elsewhere `false`.
pub fn game_running() -> bool {
    let Ok(rd) = std::fs::read_dir("/proc") else { return false };
    let me = std::process::id().to_string();
    for e in rd.flatten() {
        let name = e.file_name();
        let Some(pid) = name.to_str() else { continue };
        if !pid.bytes().all(|b| b.is_ascii_digit()) || pid == me {
            continue;
        }
        if let Ok(cmd) = std::fs::read(e.path().join("cmdline")) {
            if cmd.split(|&b| b == 0).any(|a| a.trim_ascii().to_ascii_lowercase().ends_with(b"recettear.exe")) {
                return true;
            }
        }
    }
    false
}

// ── the Proton the game runs on ──────────────────────────────────────────────────────────────────────────────

/// The Proton series the mods are tested on (docs/STEAMDECK.md "Recommended Proton").
pub const TESTED_PROTON: &str = "11.0";
/// The versioned Proton to pick when Experimental moves on (tested 2026-12-06).
pub const TESTED_PROTON_PIN: &str = "11.0-3";
/// The exact build tested.
pub const TESTED_PROTON_BUILD: &str = "experimental-11.0-20261203b-x86_64";

/// What Proton last ran the game: `compatdata/<appid>/config_info` (line 1 the prefix version `11.0-100`, line 2 a
/// path inside the tool, `…/Proton - Experimental/files/share/fonts/`) + that tool's `version` file (the build).
#[derive(Debug, Clone, PartialEq, Eq)]
pub struct ProtonInfo {
    pub version: String,
    pub tool: String,
    pub build: Option<String>,
}

impl ProtonInfo {
    /// The tested series (major.minor of the prefix version).
    pub fn tested_series(&self) -> bool {
        self.version.split('-').next() == Some(TESTED_PROTON)
    }
}

pub fn proton_info(library: &Path, appid: u32) -> Option<ProtonInfo> {
    let text = std::fs::read_to_string(library.join("steamapps").join("compatdata").join(appid.to_string()).join("config_info")).ok()?;
    parse_proton_info(&text, |tool_dir| std::fs::read_to_string(tool_dir.join("version")).ok())
}

pub fn parse_proton_info(config_info: &str, read_version: impl Fn(&Path) -> Option<String>) -> Option<ProtonInfo> {
    let mut lines = config_info.lines();
    let version = lines.next()?.trim().to_owned();
    let path = lines.next().unwrap_or("");
    let tool_dir = path.find("/files/").map(|i| PathBuf::from(&path[..i]));
    let tool = tool_dir.as_ref().and_then(|d| d.file_name()).map(|n| n.to_string_lossy().into_owned()).unwrap_or_else(|| "Proton".into());
    let build = tool_dir.as_deref().and_then(&read_version).and_then(|v| v.split_whitespace().nth(1).map(str::to_owned));
    Some(ProtonInfo { version, tool, build })
}

// ── binary KeyValues (shortcuts.vdf) ─────────────────────────────────────────────────────────────────────────

/// A binary-VDF value.  Unknown type bytes are refused (we never rewrite a file we can't round-trip).
#[derive(Debug, Clone, PartialEq)]
pub enum Kv {
    Map(Vec<(String, Kv)>),
    Str(String),
    Int(i32),
    Float(f32),
    U64(u64),
}

impl Kv {
    pub fn get(&self, key: &str) -> Option<&Kv> {
        match self {
            Kv::Map(v) => v.iter().find(|(k, _)| k.eq_ignore_ascii_case(key)).map(|(_, x)| x),
            _ => None,
        }
    }
    pub fn as_str(&self) -> Option<&str> {
        if let Kv::Str(s) = self { Some(s) } else { None }
    }
}

fn read_cstr(b: &[u8], p: &mut usize) -> Result<String> {
    let end = b[*p..].iter().position(|&c| c == 0).context("unterminated string")?;
    let s = String::from_utf8_lossy(&b[*p..*p + end]).into_owned();
    *p += end + 1;
    Ok(s)
}

fn parse_map(b: &[u8], p: &mut usize) -> Result<Vec<(String, Kv)>> {
    let mut out = Vec::new();
    loop {
        let t = *b.get(*p).context("truncated")?;
        *p += 1;
        if t == 0x08 {
            return Ok(out);
        }
        let key = read_cstr(b, p)?;
        let v = match t {
            0x00 => Kv::Map(parse_map(b, p)?),
            0x01 => Kv::Str(read_cstr(b, p)?),
            0x02 => {
                let v = i32::from_le_bytes(b.get(*p..*p + 4).context("truncated")?.try_into()?);
                *p += 4;
                Kv::Int(v)
            }
            0x03 => {
                let v = f32::from_le_bytes(b.get(*p..*p + 4).context("truncated")?.try_into()?);
                *p += 4;
                Kv::Float(v)
            }
            0x07 => {
                let v = u64::from_le_bytes(b.get(*p..*p + 8).context("truncated")?.try_into()?);
                *p += 8;
                Kv::U64(v)
            }
            _ => bail!("unknown binary VDF type {t:#x} at {}", *p - 1),
        };
        out.push((key, v));
    }
}

/// Parse a binary VDF file body (a sequence of top-level entries, ending with 0x08).
pub fn kv_parse(b: &[u8]) -> Result<Vec<(String, Kv)>> {
    let mut p = 0;
    let v = parse_map(b, &mut p)?;
    Ok(v)
}

fn write_map(out: &mut Vec<u8>, m: &[(String, Kv)]) {
    for (k, v) in m {
        let (t, body): (u8, Vec<u8>) = match v {
            Kv::Map(inner) => {
                let mut x = Vec::new();
                write_map(&mut x, inner);
                (0x00, x)
            }
            Kv::Str(s) => (0x01, [s.as_bytes(), &[0]].concat()),
            Kv::Int(i) => (0x02, i.to_le_bytes().to_vec()),
            Kv::Float(f) => (0x03, f.to_le_bytes().to_vec()),
            Kv::U64(u) => (0x07, u.to_le_bytes().to_vec()),
        };
        out.push(t);
        out.extend_from_slice(k.as_bytes());
        out.push(0);
        out.extend(body);
    }
    out.push(0x08);
}

pub fn kv_write(m: &[(String, Kv)]) -> Vec<u8> {
    let mut out = Vec::new();
    write_map(&mut out, m);
    out
}

// ── non-Steam shortcuts ──────────────────────────────────────────────────────────────────────────────────────

/// A non-Steam shortcut we add (the launcher itself, in Game Mode).
#[derive(Debug, Clone)]
pub struct Shortcut {
    pub name: String,
    pub exe: PathBuf,
    pub start_dir: PathBuf,
    pub launch_options: String,
    pub icon: Option<PathBuf>,
}

/// Steam's id for a non-Steam shortcut: crc32(quoted exe + name) | 0x80000000 (the id the grid artwork
/// files are named after: `<id>.png` / `<id>p.png` / `<id>_hero.png` / `<id>_logo.png`).
pub fn shortcut_appid(exe_quoted: &str, name: &str) -> u32 {
    crc32(format!("{exe_quoted}{name}").as_bytes()) | 0x8000_0000
}

fn crc32(data: &[u8]) -> u32 {
    let mut c: u32 = 0xffff_ffff;
    for &b in data {
        c ^= b as u32;
        for _ in 0..8 {
            c = if c & 1 != 0 { (c >> 1) ^ 0xedb8_8320 } else { c >> 1 };
        }
    }
    !c
}

fn quoted(p: &Path) -> String {
    format!("\"{}\"", p.display())
}

/// Add (or update in place: matched by name) a shortcut in a parsed `shortcuts.vdf`.  Returns its appid.
pub fn shortcuts_upsert(root: &mut Vec<(String, Kv)>, s: &Shortcut) -> Result<u32> {
    if root.is_empty() {
        root.push(("shortcuts".into(), Kv::Map(Vec::new())));
    }
    let Some((_, Kv::Map(list))) = root.iter_mut().find(|(k, _)| k.eq_ignore_ascii_case("shortcuts")) else {
        bail!("shortcuts.vdf has no 'shortcuts' map");
    };
    let exe_q = quoted(&s.exe);
    let appid = shortcut_appid(&exe_q, &s.name);
    let mut fields: Vec<(String, Kv)> = vec![
        ("appid".into(), Kv::Int(appid as i32)),
        ("AppName".into(), Kv::Str(s.name.clone())),
        ("Exe".into(), Kv::Str(exe_q)),
        ("StartDir".into(), Kv::Str(quoted(&s.start_dir))),
        ("icon".into(), Kv::Str(s.icon.as_ref().map(|p| p.display().to_string()).unwrap_or_default())),
        ("ShortcutPath".into(), Kv::Str(String::new())),
        ("LaunchOptions".into(), Kv::Str(s.launch_options.clone())),
        ("IsHidden".into(), Kv::Int(0)),
        ("AllowDesktopConfig".into(), Kv::Int(1)),
        ("AllowOverlay".into(), Kv::Int(1)),
        ("OpenVR".into(), Kv::Int(0)),
        ("Devkit".into(), Kv::Int(0)),
        ("DevkitGameID".into(), Kv::Str(String::new())),
        ("DevkitOverrideAppID".into(), Kv::Int(0)),
        ("LastPlayTime".into(), Kv::Int(0)),
        ("FlatpakAppID".into(), Kv::Str(String::new())),
        ("tags".into(), Kv::Map(Vec::new())),
    ];
    if let Some((_, existing)) = list.iter_mut().find(|(_, e)| e.get("AppName").and_then(Kv::as_str) == Some(&s.name)) {
        // keep what Steam / the user set (play time, tags, hidden), refresh ours
        if let Kv::Map(old) = existing {
            for keep in ["LastPlayTime", "tags", "IsHidden"] {
                if let Some((_, v)) = old.iter().find(|(k, _)| k.eq_ignore_ascii_case(keep)) {
                    if let Some(slot) = fields.iter_mut().find(|(k, _)| k == keep) {
                        slot.1 = v.clone();
                    }
                }
            }
        }
        *existing = Kv::Map(fields);
    } else {
        let idx = list.iter().filter_map(|(k, _)| k.parse::<u32>().ok()).max().map_or(0, |m| m + 1);
        list.push((idx.to_string(), Kv::Map(fields)));
    }
    Ok(appid)
}

/// Steam user dirs (`userdata/<accountid>`), the most recent login first (`config/loginusers.vdf`).
pub fn user_dirs() -> Vec<PathBuf> {
    let mut out = Vec::new();
    for root in steam_roots() {
        let ud = root.join("userdata");
        let Ok(rd) = std::fs::read_dir(&ud) else { continue };
        let mut dirs: Vec<PathBuf> = rd
            .flatten()
            .map(|e| e.path())
            .filter(|p| p.is_dir() && p.file_name().and_then(|n| n.to_str()).is_some_and(|n| n != "0" && n.bytes().all(|b| b.is_ascii_digit())))
            .collect();
        let recent = std::fs::read_to_string(root.join("config").join("loginusers.vdf")).ok().and_then(|t| most_recent_account(&t));
        dirs.sort_by_key(|p| p.file_name().and_then(|n| n.to_str()).and_then(|n| n.parse::<u64>().ok()) != recent);
        for d in dirs {
            if !out.contains(&d) {
                out.push(d);
            }
        }
    }
    out
}

/// The account id (steamid64 − 76561197960265728) of the `"MostRecent" "1"` login in `loginusers.vdf`.
pub fn most_recent_account(vdf: &str) -> Option<u64> {
    let mut cur: Option<u64> = None;
    for line in vdf.lines() {
        let t = line.trim().trim_matches('"');
        if t.len() == 17 && t.bytes().all(|b| b.is_ascii_digit()) {
            cur = t.parse().ok();
        }
        let l = line.trim().to_ascii_lowercase();
        if l.starts_with("\"mostrecent\"") && l.ends_with("\"1\"") {
            return cur.map(|id| id - 76_561_197_960_265_728);
        }
    }
    None
}

/// Add / refresh a shortcut for a Steam user: `config/shortcuts.vdf` (backup `shortcuts.vdf.rml-backup` once;
/// created when missing) + optional grid artwork.  Steam reads the file when it starts: on a Deck, returning to
/// Game Mode restarts it.  Returns the appid.
pub fn add_shortcut(user_dir: &Path, s: &Shortcut, art: &BTreeMap<&str, &[u8]>) -> Result<u32> {
    let cfg = user_dir.join("config");
    std::fs::create_dir_all(&cfg).with_context(|| format!("creating {}", cfg.display()))?;
    let path = cfg.join("shortcuts.vdf");
    let mut root = match std::fs::read(&path) {
        Ok(b) if !b.is_empty() => {
            let bak = cfg.join("shortcuts.vdf.rml-backup");
            if !bak.exists() {
                std::fs::write(&bak, &b).with_context(|| format!("backing up to {}", bak.display()))?;
            }
            kv_parse(&b).context("shortcuts.vdf: unreadable (left untouched)")?
        }
        _ => Vec::new(),
    };
    let appid = shortcuts_upsert(&mut root, s)?;
    let tmp = cfg.join("shortcuts.vdf.rml-tmp");
    std::fs::write(&tmp, kv_write(&root))?;
    std::fs::rename(&tmp, &path)?;
    if !art.is_empty() {
        let grid = cfg.join("grid");
        std::fs::create_dir_all(&grid)?;
        for (suffix, bytes) in art {
            std::fs::write(grid.join(format!("{appid}{suffix}")), bytes)?;
        }
    }
    Ok(appid)
}

/// Whether a user's `shortcuts.vdf` has a shortcut named `name`.
pub fn has_shortcut(user_dir: &Path, name: &str) -> bool {
    std::fs::read(user_dir.join("config").join("shortcuts.vdf"))
        .ok()
        .and_then(|b| kv_parse(&b).ok())
        .and_then(|root| root.into_iter().find(|(k, _)| k.eq_ignore_ascii_case("shortcuts")).map(|(_, v)| v))
        .is_some_and(|list| match list {
            Kv::Map(v) => v.iter().any(|(_, e)| e.get("AppName").and_then(Kv::as_str) == Some(name)),
            _ => false,
        })
}

#[cfg(test)]
mod tests {
    use super::*;

    const REG: &str = "WINE REGISTRY Version 2\n;; All keys relative to \\\\User\n\n#arch=win64\n\n[Software\\\\Wine\\\\AppDefaults\\\\rayne1.exe\\\\DllOverrides] 1700000000\n#time=1da\n\"d3d8\"=\"native\"\n\n[Software\\\\Wine\\\\Fonts] 1700000000\n\"LogPixels\"=dword:00000060\n";

    #[test]
    fn override_add_remove_roundtrip() {
        assert!(!reg_has_override(REG));
        let on = reg_with_override(REG, true);
        assert!(reg_has_override(&on));
        assert!(on.contains("rayne1.exe")); // other games' overrides stay
        assert_eq!(reg_with_override(&on, true), on); // idempotent
        let off = reg_with_override(&on, false);
        assert!(!reg_has_override(&off));
        assert!(!off.contains("recettear.exe")); // our key dropped when it held only ours
        assert!(off.contains("LogPixels"));
    }

    #[test]
    fn override_kept_beside_other_values() {
        let with = format!("{REG}\n{REG_KEY} 1\n#time=1\n\"dinput8\"=\"native\"\n");
        let on = reg_with_override(&with, true);
        assert!(reg_has_override(&on) && on.contains("dinput8"));
        let off = reg_with_override(&on, false);
        assert!(!reg_has_override(&off) && off.contains("dinput8") && off.contains("recettear.exe"));
    }

    #[test]
    fn finds_app_through_appmanifest() {
        let t = tempfile::tempdir().unwrap();
        let lib = t.path().join("sd");
        std::fs::create_dir_all(lib.join("steamapps/common/Recettear")).unwrap();
        std::fs::write(lib.join("steamapps/common/Recettear/recettear.exe"), b"x").unwrap();
        std::fs::write(lib.join("steamapps/appmanifest_70400.acf"), "\"AppState\"\n{\n\t\"installdir\"\t\t\"Recettear\"\n}\n").unwrap();
        let a = find_app_in(&[t.path().join("none"), lib.clone()], APPID, "recettear.exe").unwrap();
        assert_eq!(a.dir, lib.join("steamapps/common/Recettear"));
        assert_eq!(library_of(&a.dir), Some(lib.clone()));
        assert!(a.user_reg(APPID).ends_with("steamapps/compatdata/70400/pfx/user.reg"));
    }

    #[test]
    fn binary_vdf_roundtrip_and_upsert() {
        let s = Shortcut {
            name: "Recettear Mods".into(),
            exe: "/home/deck/.local/share/recettear-mod-loader/recettear-launcher".into(),
            start_dir: "/home/deck/.local/share/recettear-mod-loader".into(),
            launch_options: "--gamemode".into(),
            icon: None,
        };
        let mut root = Vec::new();
        root.push((
            "shortcuts".to_string(),
            Kv::Map(vec![(
                "0".into(),
                Kv::Map(vec![("AppName".into(), Kv::Str("Other".into())), ("LastPlayTime".into(), Kv::Int(5)), ("x".into(), Kv::U64(9))]),
            )]),
        ));
        let id = shortcuts_upsert(&mut root, &s).unwrap();
        assert!(id & 0x8000_0000 != 0);
        let bytes = kv_write(&root);
        let back = kv_parse(&bytes).unwrap();
        assert_eq!(back, root);
        let Kv::Map(list) = &back[0].1 else { panic!() };
        assert_eq!(list.len(), 2);
        assert_eq!(list[1].0, "1");
        // upsert again: same entry, play time kept
        let mut again = back.clone();
        if let Kv::Map(l) = &mut again[0].1 {
            if let Kv::Map(f) = &mut l[1].1 {
                f.iter_mut().find(|(k, _)| k == "LastPlayTime").unwrap().1 = Kv::Int(42);
            }
        }
        shortcuts_upsert(&mut again, &s).unwrap();
        let Kv::Map(l2) = &again[0].1 else { panic!() };
        assert_eq!(l2.len(), 2);
        assert_eq!(l2[1].1.get("LastPlayTime"), Some(&Kv::Int(42)));
        assert!(kv_parse(&[0x09, b'a', 0]).is_err());
    }

    /// `RML_SHORTCUTS_VDF=/path/to/a/real/shortcuts.vdf cargo test`: a real file round-trips byte for byte.
    #[test]
    fn real_shortcuts_vdf_roundtrips() {
        let Some(p) = std::env::var_os("RML_SHORTCUTS_VDF") else { return };
        let b = std::fs::read(p).unwrap();
        assert_eq!(kv_write(&kv_parse(&b).unwrap()), b);
    }

    #[test]
    fn proton_info_from_config_info() {
        let ci = "11.0-100\n/home/deck/.local/share/Steam/steamapps/common/Proton - Experimental/files/share/fonts/\n";
        let p = parse_proton_info(ci, |d| {
            assert!(d.ends_with("Proton - Experimental"));
            Some("1796320464 experimental-11.0-20261203b-x86_64\n".into())
        })
        .unwrap();
        assert_eq!(p.tool, "Proton - Experimental");
        assert_eq!(p.build.as_deref(), Some(TESTED_PROTON_BUILD));
        assert!(p.tested_series());
        let old = parse_proton_info("10.0-201\n/x/Proton 10.0/files/lib/\n", |_| None).unwrap();
        assert!(!old.tested_series() && old.tool == "Proton 10.0" && old.build.is_none());
    }

    #[test]
    fn crc_and_recent_login() {
        assert_eq!(crc32(b"123456789"), 0xcbf4_3926);
        let v = "\"users\"\n{\n\t\"76561198048405525\"\n\t{\n\t\t\"MostRecent\"\t\t\"0\"\n\t}\n\t\"76561198048405526\"\n\t{\n\t\t\"MostRecent\"\t\t\"1\"\n\t}\n}\n";
        assert_eq!(most_recent_account(v), Some(76561198048405526 - 76_561_197_960_265_728));
    }
}
