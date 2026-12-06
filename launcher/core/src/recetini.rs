//! `recet.ini` — the game's own settings (what the Configuration Tool `custom.exe` edits), and the rows the
//! launcher offers instead of that tool.  Labels and keys are the tool's own, measured (openrecet
//! `docs/formats/recet-ini.md` "The Configuration Tool").  Edits keep every other line as it was; the game rewrites
//! `[config] se/mu` (and the window position) when it exits, so write with the game closed.

use anyhow::{Context, Result};
use std::path::Path;

/// One checkbox of the Configuration Tool that still matters with the loader (screen mode, resolution, window
/// position and the FPS limit are superseded by the loader's Display / pacing settings).
pub struct GameToggle {
    pub key: &'static str,
    pub label: &'static str,
    pub group: &'static str,
    /// The tool shows this one inverted (Show FPS Counter = `dispfps=0`).
    pub inverted: bool,
    pub note: Option<&'static str>,
}

pub const GAME_TOGGLES: &[GameToggle] = &[
    GameToggle { key: "dispfps", label: "Show FPS Counter", group: "General", inverted: true, note: None },
    GameToggle { key: "usetree", label: "Don't display trees outside of map", group: "Dungeon", inverted: false, note: None },
    GameToggle { key: "easydisp", label: "Use simple models in dungeons", group: "Dungeon", inverted: false, note: None },
    GameToggle { key: "nolight", label: "No light processing in dungeon maps", group: "Dungeon", inverted: false, note: None },
    GameToggle { key: "usefog", label: "Don't use fog", group: "Dungeon", inverted: false, note: None },
    GameToggle { key: "nolight_s", label: "No light processing in store", group: "Store", inverted: false, note: None },
    GameToggle { key: "toorioff", label: "Don't draw people outside the store", group: "Store", inverted: false, note: None },
    GameToggle { key: "uselighttex", label: "Disable complex lights", group: "Everywhere", inverted: false, note: None },
    GameToggle { key: "texlevel", label: "Lower resolution map textures", group: "Everywhere", inverted: false, note: None },
    GameToggle { key: "usemipmap", label: "Disable mipmaps", group: "Everywhere", inverted: false, note: None },
    GameToggle { key: "sfnouse", label: "Disable screen effects", group: "Everywhere", inverted: false, note: None },
    GameToggle {
        key: "s_easydisp",
        label: "Reduced processing mode",
        group: "Everywhere",
        inverted: false,
        note: Some("also changes play: kills give EXP straight away, no orbs"),
    },
];

/// The tool's rows the loader replaces (shown greyed, with where the setting lives now).
pub const SUPERSEDED: &[(&str, &str)] = &[
    ("Screen Mode / Screen Resolution", "Settings → Display mode (borderless at the screen's size)"),
    ("Save Window Location", "not needed: borderless fills the screen"),
    ("FPS Limit", "Settings → Low-refresh pacing (keeps full speed at any refresh rate)"),
];

/// The pad column the game reads its controller from: `[option] pad10..18` (Up, Right, Down, Left, Confirm/Action,
/// Cancel/Skill, Item Details/Skill Select, Camera Change, Pause Menu) + `skill10..14` (Skill 1..5).  A value 40..43
/// is the first pad's POV / left stick, 44 + n its DirectInput button n (openrecet `docs/formats/recet-ini.md`
/// "Pad codes").  An Xbox pad — Steam Input's virtual one on the Deck — enumerates A B X Y LB RB View Menu L3 R3 =
/// buttons 0..9, so the game's default (buttons 0..4) puts Pause on LB and no Skill on the pad.
pub const PAD_KEYS: [&str; 14] = [
    "pad10", "pad11", "pad12", "pad13", "pad14", "pad15", "pad16", "pad17", "pad18", "skill10", "skill11", "skill12",
    "skill13", "skill14",
];
/// The game's defaults (also what a missing key means).
pub const PAD_STOCK: [i64; 14] = [40, 41, 42, 43, 44, 45, 46, 47, 48, 0, 0, 0, 0, 0];
/// Ours: A confirm, B cancel, X item details, Y camera, Menu (☰) pause; Skill 1..5 = LB, RB, View, L3, R3 (the
/// free camera / first person turn on Skill 1 / 2 and reset on Skill 5; the right stick comes through XInput).
pub const PAD_RECOMMENDED: [i64; 14] = [40, 41, 42, 43, 44, 45, 46, 47, 51, 48, 49, 50, 52, 53];
/// One line per binding, for the UI.
pub const PAD_RECOMMENDED_TEXT: &str =
    "A confirm · B cancel · X item details · Y camera · ☰ pause menu · LB / RB / View / L3 / R3 = Skill 1–5";

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum PadLayout {
    Stock,
    Recommended,
    Custom,
}

/// An ini file kept as lines (CRLF / LF preserved per file).
#[derive(Debug, Clone, Default)]
pub struct Ini {
    lines: Vec<String>,
    crlf: bool,
}

impl Ini {
    pub fn parse(text: &str) -> Self {
        Ini { lines: text.lines().map(str::to_owned).collect(), crlf: text.contains("\r\n") }
    }
    pub fn load(path: &Path) -> Result<Self> {
        Ok(Self::parse(&std::fs::read_to_string(path).with_context(|| format!("reading {}", path.display()))?))
    }

    fn find(&self, section: &str, key: &str) -> (Option<usize>, Option<usize>) {
        let (mut in_sec, mut sec_end, mut hit) = (false, None, None);
        for (i, l) in self.lines.iter().enumerate() {
            let t = l.trim();
            if t.starts_with('[') {
                if in_sec {
                    sec_end = Some(i);
                    break;
                }
                in_sec = t.trim_matches(|c| c == '[' || c == ']').eq_ignore_ascii_case(section);
                continue;
            }
            if in_sec {
                if let Some((k, _)) = t.split_once('=') {
                    if k.trim().eq_ignore_ascii_case(key) {
                        hit = Some(i);
                    }
                }
                sec_end = Some(i + 1);
            }
        }
        (hit, sec_end)
    }

    pub fn get_int(&self, section: &str, key: &str) -> Option<i64> {
        let (hit, _) = self.find(section, key);
        hit.and_then(|i| self.lines[i].split_once('=').and_then(|(_, v)| v.trim().parse().ok()))
    }

    pub fn set_int(&mut self, section: &str, key: &str, v: i64) {
        let line = format!("{key}={v}");
        match self.find(section, key) {
            (Some(i), _) => self.lines[i] = line,
            (None, Some(end)) => self.lines.insert(end, line),
            (None, None) => {
                self.lines.push(format!("[{section}]"));
                self.lines.push(line);
            }
        }
    }

    pub fn to_text(&self) -> String {
        let nl = if self.crlf { "\r\n" } else { "\n" };
        let mut s = self.lines.join(nl);
        s.push_str(nl);
        s
    }

    pub fn save(&self, path: &Path) -> Result<()> {
        std::fs::write(path, self.to_text()).with_context(|| format!("writing {}", path.display()))
    }

    pub fn pad_layout(&self) -> PadLayout {
        let cur: Vec<i64> = PAD_KEYS.iter().zip(PAD_STOCK).map(|(k, d)| self.get_int("option", k).unwrap_or(d)).collect();
        if cur == PAD_RECOMMENDED {
            PadLayout::Recommended
        } else if cur == PAD_STOCK {
            PadLayout::Stock
        } else {
            PadLayout::Custom
        }
    }
    pub fn set_pad_layout(&mut self, layout: PadLayout) {
        let vals = match layout {
            PadLayout::Recommended => PAD_RECOMMENDED,
            PadLayout::Stock => PAD_STOCK,
            PadLayout::Custom => return,
        };
        for (k, v) in PAD_KEYS.iter().zip(vals) {
            self.set_int("option", k, v);
        }
    }

    /// A toggle's state as the tool shows it.
    pub fn toggle(&self, t: &GameToggle) -> bool {
        let v = self.get_int("setup", t.key).unwrap_or(0) != 0;
        v != t.inverted
    }
    pub fn set_toggle(&mut self, t: &GameToggle, on: bool) {
        self.set_int("setup", t.key, (on != t.inverted) as i64);
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn edits_in_place_and_keeps_the_rest() {
        let src = "[setup]\r\nwinmode=1\r\ndispfps=1\r\nusefog=0\r\n[option]\r\npad00=1\r\n[config]\r\nse=9\r\n";
        let mut ini = Ini::parse(src);
        let fps = GAME_TOGGLES.iter().find(|t| t.key == "dispfps").unwrap();
        let fog = GAME_TOGGLES.iter().find(|t| t.key == "usefog").unwrap();
        assert!(!ini.toggle(fps)); // dispfps=1 = counter hidden (the tool's inversion)
        assert!(!ini.toggle(fog));
        ini.set_toggle(fps, true);
        ini.set_toggle(fog, true);
        let t = ini.to_text();
        assert_eq!(t, "[setup]\r\nwinmode=1\r\ndispfps=0\r\nusefog=1\r\n[option]\r\npad00=1\r\n[config]\r\nse=9\r\n");
        // a missing key lands at the end of its section
        let mut ini = Ini::parse(&t);
        let st = GAME_TOGGLES.iter().find(|t| t.key == "sfnouse").unwrap();
        ini.set_toggle(st, true);
        assert!(ini.to_text().contains("usefog=1\r\nsfnouse=1\r\n[option]"));
        assert_eq!(ini.get_int("config", "se"), Some(9));
    }

    #[test]
    fn pad_layouts() {
        let mut ini = Ini::parse("[setup]\nwinmode=1\n[option]\npad10=40\npad18=48\nskill10=0\n[config]\nse=9\n");
        assert_eq!(ini.pad_layout(), PadLayout::Stock); // missing keys = the game's defaults
        ini.set_pad_layout(PadLayout::Recommended);
        assert_eq!(ini.pad_layout(), PadLayout::Recommended);
        assert_eq!(ini.get_int("option", "pad18"), Some(51));
        assert_eq!(ini.get_int("option", "skill14"), Some(53));
        assert!(ini.to_text().ends_with("skill14=53\n[config]\nse=9\n"));
        ini.set_int("option", "pad14", 45);
        assert_eq!(ini.pad_layout(), PadLayout::Custom);
        ini.set_pad_layout(PadLayout::Stock);
        assert_eq!(ini.pad_layout(), PadLayout::Stock);
        assert_eq!(ini.get_int("option", "pad18"), Some(48));
    }
}
