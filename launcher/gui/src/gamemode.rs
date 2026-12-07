//! The simple, controller-first screen: Steam Deck Game Mode (`--gamemode`, or a gamescope session) and the
//! first-run setup a double-click on the downloaded binary opens.  Big rows; D-pad / stick move, A selects,
//! B goes back, Left / Right change a setting; touch and mouse work too.
//!
//! Play = the real Steam game (play time, cloud, overlay as usual); the launcher closes behind it in Game Mode.
//! Modded / stock is a lasting choice: the Recettear tile in the library starts the same way.  Stock parks the
//! loader DLL (`d3d8.dll.rml-off`), so the game is untouched even if the loader itself is what broke.

use crate::pad::Pad;
use crate::platform::{self, PrefixState};
use crate::App;
use eframe::egui;
use rml_core::gamedir::ProxyState;
use rml_core::modconfig::{ConfigValue, FieldKind};
use std::time::{Duration, Instant};

#[derive(Clone, PartialEq)]
pub enum Screen {
    Setup,
    Home,
    Mods,
    Settings,
    GameSettings,
    /// A message with one OK button (back to Home); `then_close` = close the launcher after it.
    Note { title: String, body: String, then_close: bool },
}

pub struct Gm {
    pub screen: Screen,
    /// Game Mode (close after Play) vs the desktop setup wizard.
    pub game_mode: bool,
    /// Focus the first row on the next frame (screen change / first pad event with nothing focused).
    pub focus_first: bool,
    /// Left / Right from the pad on the focused row (-1 / +1), consumed by Settings.
    pub lr: i32,
    /// Close the launcher at this time (after "Starting Recettear…").
    pub close_at: Option<Instant>,
    pub setup_log: Vec<String>,
}

impl Gm {
    pub fn new(screen: Screen, game_mode: bool) -> Self {
        Gm { screen, game_mode, focus_first: true, lr: 0, close_at: None, setup_log: Vec::new() }
    }
    fn go(&mut self, s: Screen) {
        self.screen = s;
        self.focus_first = true;
    }
}

const GOLD: egui::Color32 = egui::Color32::from_rgb(243, 210, 122);
const TEXT: egui::Color32 = egui::Color32::from_rgb(235, 228, 214);
const DIM: egui::Color32 = egui::Color32::from_rgb(160, 150, 135);
const OK: egui::Color32 = egui::Color32::from_rgb(120, 200, 120);
const WARN: egui::Color32 = egui::Color32::from_rgb(230, 160, 70);

/// A big full-width row button.
fn row(ui: &mut egui::Ui, text: &str, sub: Option<&str>, accent: bool) -> egui::Response {
    let mut job = egui::text::LayoutJob::default();
    job.append(text, 0.0, egui::TextFormat { font_id: egui::FontId::proportional(26.0), color: if accent { GOLD } else { TEXT }, ..Default::default() });
    if let Some(s) = sub {
        job.append(&format!("   {s}"), 0.0, egui::TextFormat { font_id: egui::FontId::proportional(18.0), color: DIM, ..Default::default() });
    }
    let fill = if accent { egui::Color32::from_rgb(74, 50, 22) } else { egui::Color32::from_rgb(44, 36, 28) };
    let r = ui.add_sized([ui.available_width(), 58.0], egui::Button::new(job).fill(fill).corner_radius(10.0));
    if ui.memory(|m| m.has_focus(r.id)) {
        // the controller's cursor (egui's own focus; Response::has_focus also needs OS window focus): a gold frame on the focused row
        ui.painter().rect_stroke(r.rect.expand(2.0), 12.0_f32, egui::Stroke::new(3.0_f32, GOLD), egui::StrokeKind::Outside);
    }
    r
}

impl App {
    /// Map a pad event: directions → arrow keys (egui moves focus with them), A → Enter (activates the focused
    /// widget), B → back; Left / Right go to the focused setting on the Settings screen.
    pub(crate) fn gm_pad_events(&mut self, raw: &mut egui::RawInput) {
        let mut evs: Vec<Pad> = self.pad_rx.as_ref().map(|rx| rx.try_iter().collect()).unwrap_or_default();
        let Some(gm) = self.gm.as_mut() else { return };
        // the keyboard speaks the same language: Escape / Backspace = B; Left / Right change a setting
        raw.events.retain(|e| match e {
            egui::Event::Key { key: egui::Key::Escape | egui::Key::Backspace, pressed, .. } => {
                if *pressed {
                    evs.push(Pad::B);
                }
                false
            }
            egui::Event::Key { key: k @ (egui::Key::ArrowLeft | egui::Key::ArrowRight), pressed, .. } if gm.screen == Screen::Settings => {
                if *pressed {
                    gm.lr = if *k == egui::Key::ArrowLeft { -1 } else { 1 };
                }
                false
            }
            _ => true,
        });
        for p in evs {
            let key = match p {
                Pad::Up => Some(egui::Key::ArrowUp),
                Pad::Down => Some(egui::Key::ArrowDown),
                Pad::Left | Pad::Right if gm.screen == Screen::Settings => {
                    gm.lr = if p == Pad::Left { -1 } else { 1 };
                    None
                }
                Pad::Left => Some(egui::Key::ArrowLeft),
                Pad::Right => Some(egui::Key::ArrowRight),
                Pad::A | Pad::Start => Some(egui::Key::Enter),
                Pad::B => {
                    match gm.screen {
                        Screen::Mods | Screen::Settings | Screen::GameSettings | Screen::Note { .. } => gm.go(Screen::Home),
                        _ => {}
                    }
                    None
                }
                _ => None,
            };
            if let Some(k) = key {
                for pressed in [true, false] {
                    raw.events.push(egui::Event::Key { key: k, physical_key: None, pressed, repeat: false, modifiers: Default::default() });
                }
            }
        }
    }

    pub(crate) fn render_gamemode(&mut self, ctx: &egui::Context) {
        // Game Mode: lay out for 1280×800 and scale to the screen (the Deck's Xwayland reports scale 2, which
        // would draw everything twice as big; a docked 4K TV gets proportionally bigger text)
        if self.gm.as_ref().is_some_and(|g| g.game_mode) {
            let native = ctx.native_pixels_per_point().unwrap_or(1.0);
            let px = ctx.screen_rect().size() * ctx.pixels_per_point();
            let want = (px.x / 1280.0).min(px.y / 800.0).max(0.5);
            let zoom = want / native;
            if (ctx.zoom_factor() - zoom).abs() > 0.01 {
                ctx.set_zoom_factor(zoom);
            }
        }
        if let Some(t) = self.gm.as_ref().and_then(|g| g.close_at) {
            if Instant::now() >= t {
                ctx.send_viewport_cmd(egui::ViewportCommand::Close);
            }
            ctx.request_repaint_after(Duration::from_millis(100));
        }
        let screen = self.gm.as_ref().map(|g| g.screen.clone()).unwrap_or(Screen::Home);
        // a screen change drops the old focus; whenever nothing has focus, the screen's first row takes it
        if self.gm.as_mut().is_some_and(|g| std::mem::take(&mut g.focus_first)) {
            ctx.memory_mut(|m| {
                if let Some(id) = m.focused() {
                    m.surrender_focus(id);
                }
            });
        }
        let focus_first = ctx.memory(|m| m.focused().is_none());
        if focus_first {
            ctx.request_repaint(); // the focus lands next frame: draw it
        }
        let bg = egui::Color32::from_rgb(26, 18, 12);
        egui::TopBottomPanel::bottom("gm_hint").frame(egui::Frame::new().fill(bg).inner_margin(10.0)).show(ctx, |ui| {
            ui.horizontal(|ui| {
                ui.label(egui::RichText::new("A  select     B  back     ✚  move     ◀ ▶  change").size(17.0).color(DIM));
                ui.with_layout(egui::Layout::right_to_left(egui::Align::Center), |ui| {
                    ui.label(egui::RichText::new(&self.status).size(15.0).color(DIM));
                });
            });
        });
        egui::CentralPanel::default().frame(egui::Frame::new().fill(bg).inner_margin(egui::Margin::symmetric(60, 28))).show(ctx, |ui| {
            ui.label(egui::RichText::new("Recettear Mods").size(40.0).color(GOLD).strong());
            ui.add_space(6.0);
            match screen {
                Screen::Setup => self.gm_setup(ui, focus_first),
                Screen::Home => self.gm_home(ui, ctx, focus_first),
                Screen::Mods => self.gm_mods(ui, focus_first),
                Screen::Settings => self.gm_settings(ui, focus_first),
                Screen::GameSettings => self.gm_game_settings(ui, focus_first),
                Screen::Note { title, body, then_close } => {
                    ui.label(egui::RichText::new(title).size(28.0).color(TEXT));
                    ui.add_space(8.0);
                    ui.label(egui::RichText::new(body).size(20.0).color(TEXT));
                    ui.add_space(20.0);
                    let r = row(ui, "OK", None, true);
                    if focus_first {
                        r.request_focus();
                    }
                    if r.clicked() {
                        if then_close {
                            ctx.send_viewport_cmd(egui::ViewportCommand::Close);
                        } else if let Some(g) = self.gm.as_mut() {
                            g.go(Screen::Home);
                        }
                    }
                }
            }
        });
    }

    fn gm_state_line(&self) -> (String, egui::Color32) {
        let Some(g) = &self.game else { return ("Recettear not found in your Steam libraries".into(), WARN) };
        let on = self.installed.iter().filter(|m| self.mod_enabled(&m.id)).count();
        match self.proxy {
            Some(ProxyState::Disabled) => ("Stock game: the loader is off".into(), WARN),
            Some(ProxyState::Installed) | Some(ProxyState::Outdated) => match platform::prefix_state(g) {
                PrefixState::NoPrefix => ("Modded — Recettear must start once from Steam first".into(), WARN),
                _ => (format!("Modded — {on} of {} mods on", self.installed.len()), OK),
            },
            _ => ("Loader not installed".into(), WARN),
        }
    }

    pub(crate) fn mod_enabled(&self, id: &str) -> bool {
        !matches!(self.mods_cfg.get(&format!("rml.enabled.{id}")), Some("false") | Some("0") | Some("off") | Some("no"))
    }

    fn gm_home(&mut self, ui: &mut egui::Ui, ctx: &egui::Context, focus_first: bool) {
        let (line, col) = self.gm_state_line();
        ui.label(egui::RichText::new(line).size(20.0).color(col));
        if let Some((p, ok)) = self.game.as_ref().and_then(platform::proton_line) {
            ui.label(egui::RichText::new(p).size(15.0).color(if ok { DIM } else { WARN }));
        }
        ui.add_space(14.0);
        let stock = self.proxy == Some(ProxyState::Disabled);
        let updates = self.installed.iter().filter(|m| self.latest_available(&m.id).is_some_and(|v| crate::newer(&v, &m.version))).count();
        let on = self.installed.iter().filter(|m| self.mod_enabled(&m.id)).count();
        let mods_sub = format!("{on} of {} on", self.installed.len());
        let upd_sub = if self.fetch_rx.is_some() { "checking…".to_string() } else if updates > 0 { format!("{updates} available") } else { "up to date".to_string() };
        let play = row(ui, "▶  Play with mods", if stock { Some("turns the loader back on") } else { None }, true);
        if focus_first {
            play.request_focus();
        }
        let play_stock = row(ui, "Play stock (no mods)", Some("if something broke"), false);
        let mods = row(ui, "Mods", Some(&mods_sub), false);
        let settings = row(ui, "Settings", Some("display, pacing, music fix…"), false);
        let game_settings = row(ui, "Game settings", Some("the Configuration Tool's options"), false);
        let orig = self.game.as_ref().and_then(platform::original_tool).is_some();
        let orig_tool = orig.then(|| row(ui, "Original configuration tool", Some("the game's own, keys and pad buttons"), false));
        let update = row(ui, "Update mods", Some(&upd_sub), false);
        let quit = row(ui, "Quit", None, false);
        ui.add_space(10.0);
        ui.label(
            egui::RichText::new("Your choice sticks: Recettear's own tile in the library starts the same way.  Hold L1 while the game starts for a one-time stock run.")
                .size(16.0)
                .color(DIM),
        );
        if play.clicked() {
            self.gm_play(ctx, false);
        }
        if play_stock.clicked() {
            self.gm_play(ctx, true);
        }
        if mods.clicked() {
            self.gm.as_mut().unwrap().go(Screen::Mods);
        }
        if settings.clicked() {
            self.gm.as_mut().unwrap().go(Screen::Settings);
        }
        if game_settings.clicked() {
            self.gm.as_mut().unwrap().go(Screen::GameSettings);
        }
        if orig_tool.is_some_and(|r| r.clicked()) {
            if let Some(g) = self.game.clone() {
                match platform::run_original_tool(&g) {
                    Ok(()) => ctx.send_viewport_cmd(egui::ViewportCommand::Close),
                    Err(e) => self.note("Couldn't start it", format!("{e:#}"), false),
                }
            }
        }
        if update.clicked() {
            self.gm_update();
        }
        if quit.clicked() {
            ctx.send_viewport_cmd(egui::ViewportCommand::Close);
        }
    }

    fn note(&mut self, title: &str, body: String, then_close: bool) {
        if let Some(g) = self.gm.as_mut() {
            g.go(Screen::Note { title: title.into(), body, then_close });
        }
    }

    /// Play modded / stock.
    fn gm_play(&mut self, ctx: &egui::Context, stock: bool) {
        let Some(g) = self.game.clone() else {
            return self.note("Recettear not found", "Install Recettear in Steam (any library, SD card too), then open Recettear Mods again.".into(), false);
        };
        if rml_core::steam::game_running() {
            return self.note("Recettear is running", "Quit the game first.".into(), false);
        }
        let pi = self.proxy_installer();
        let r = if stock {
            pi.set_stock(&g, true).map(|_| ())
        } else {
            pi.install(&g).map(|_| ()).and_then(|_| platform::ensure_override(&g).map(|_| ()))
        };
        self.proxy = self.detect_proxy();
        if let Err(e) = r {
            return self.note("Couldn't prepare the game", format!("{e:#}"), false);
        }
        let first_run = !stock && platform::prefix_state(&g) == PrefixState::NoPrefix;
        match platform::launch(&g, &self.game_exe) {
            Ok(msg) => {
                platform::log(&format!("play ({}): {msg}", if stock { "stock" } else { "modded" }));
                self.status = msg;
                if first_run {
                    let close = self.gm.as_ref().is_some_and(|x| x.game_mode);
                    return self.note(
                        "First start on this device",
                        "Proton is setting Recettear up, so this first run has no mods.\nQuit the game, then press Play here again: the mods load from then on.".into(),
                        close,
                    );
                }
                if let Some(gm) = self.gm.as_mut() {
                    if gm.game_mode {
                        gm.close_at = Some(Instant::now() + Duration::from_millis(1500));
                    }
                }
                let what = if stock { "stock" } else { "with mods" };
                self.status = format!("starting Recettear {what}…");
                ctx.request_repaint();
            }
            Err(e) => self.note("Couldn't start the game", format!("{e:#}"), false),
        }
    }

    fn gm_update(&mut self) {
        if self.fetch_rx.is_some() {
            self.status = "still checking the mod list…".into();
            return;
        }
        let todo: Vec<(String, String)> = self
            .installed
            .iter()
            .filter_map(|m| self.latest_available(&m.id).filter(|v| crate::newer(v, &m.version)).map(|v| (m.id.clone(), v)))
            .collect();
        if todo.is_empty() {
            return self.note("Up to date", "Every installed mod is at its latest version.".into(), false);
        }
        let mut done = Vec::new();
        for (id, v) in &todo {
            self.do_install(id, v, Default::default());
            done.push(format!("{id} → {v}: {}", self.status));
        }
        self.note("Updated", done.join("\n"), false);
    }

    fn gm_mods(&mut self, ui: &mut egui::Ui, focus_first: bool) {
        ui.label(egui::RichText::new("Mods — A turns one on / off (applies at the next start)").size(20.0).color(TEXT));
        ui.add_space(10.0);
        let rows: Vec<(String, String, String)> = self
            .installed
            .iter()
            .map(|m| (m.id.clone(), m.manifest.as_ref().map(|x| x.name.clone()).unwrap_or_else(|| m.id.clone()), m.version.clone()))
            .collect();
        let mut flip: Option<String> = None;
        egui::ScrollArea::vertical().show(ui, |ui| {
            for (i, (id, name, ver)) in rows.iter().enumerate() {
                let on = self.mod_enabled(id);
                let label = format!("{}  {name}", if on { "●" } else { "○" });
                let r = row(ui, &label, Some(&format!("v{ver}  {}", if on { "on" } else { "off" })), on);
                if focus_first && i == 0 {
                    r.request_focus();
                }
                if ui.memory(|m| m.has_focus(r.id)) {
                    r.scroll_to_me(None);
                }
                if r.clicked() {
                    flip = Some(id.clone());
                }
            }
            let back = row(ui, "Back", None, false);
            if focus_first && rows.is_empty() {
                back.request_focus();
            }
            if back.clicked() {
                self.gm.as_mut().unwrap().go(Screen::Home);
            }
        });
        if let Some(id) = flip {
            let key = format!("rml.enabled.{id}");
            if self.mod_enabled(&id) {
                self.mods_cfg.set(&key, "false");
            } else {
                self.mods_cfg.remove(&key);
            }
            self.save_mods_cfg();
        }
    }

    fn gm_settings(&mut self, ui: &mut egui::Ui, focus_first: bool) {
        ui.label(egui::RichText::new("Settings — ◀ ▶ or A to change (applies at the next start)").size(20.0).color(TEXT));
        ui.add_space(10.0);
        let lr = self.gm.as_mut().map(|g| std::mem::take(&mut g.lr)).unwrap_or(0);
        // the settings a handheld player wants; the rest stay in the desktop launcher
        let keep = ["display", "aspect", "vsync", "pace", "powersave", "bgmloop", "keepactive"];
        let fields: Vec<_> = self.loader_schema.config.iter().filter(|f| keep.contains(&f.key.as_str())).cloned().collect();
        let mut changed = false;
        egui::ScrollArea::vertical().show(ui, |ui| {
            for (i, f) in fields.iter().enumerate() {
                let label = f.label.clone().unwrap_or_else(|| f.key.clone());
                let cur = f.current(&self.loader_cfg, "");
                let shown = match f.kind {
                    FieldKind::Bool => (if cur.as_bool() { "on" } else { "off" }).to_string(),
                    _ => cur.clone().into_text(),
                };
                let r = row(ui, &label, Some(&shown), false);
                if focus_first && i == 0 {
                    r.request_focus();
                }
                if ui.memory(|m| m.has_focus(r.id)) {
                    r.scroll_to_me(None);
                    if let Some(d) = &f.description {
                        r.clone().on_hover_text(d);
                    }
                }
                let step = if r.clicked() { 1 } else if ui.memory(|m| m.has_focus(r.id)) { lr } else { 0 };
                if step != 0 {
                    let next = match f.kind {
                        FieldKind::Bool => Some(ConfigValue::Bool(!cur.as_bool())),
                        FieldKind::Text if !f.values.is_empty() => {
                            let s = cur.into_text();
                            let n = f.values.len() as i32;
                            let at = f.values.iter().position(|v| *v == s).map_or(0, |p| p as i32);
                            Some(ConfigValue::Text(f.values[((at + step).rem_euclid(n)) as usize].clone()))
                        }
                        FieldKind::Int => {
                            let v = cur.as_f64() as i64 + step as i64;
                            let lo = f.min.unwrap_or(i64::MIN as f64) as i64;
                            let hi = f.max.unwrap_or(i64::MAX as f64) as i64;
                            Some(ConfigValue::Int(v.clamp(lo, hi)))
                        }
                        _ => None,
                    };
                    if let Some(v) = next {
                        f.store(&mut self.loader_cfg, "", v);
                        changed = true;
                    }
                }
            }
            if row(ui, "Back", None, false).clicked() {
                self.gm.as_mut().unwrap().go(Screen::Home);
            }
        });
        if changed {
            self.save_loader_cfg();
        }
    }

    /// The Configuration Tool's options that still matter (recet.ini); the superseded ones listed below.
    fn gm_game_settings(&mut self, ui: &mut egui::Ui, focus_first: bool) {
        use rml_core::recetini::{Ini, GAME_TOGGLES, SUPERSEDED};
        ui.label(egui::RichText::new("Game settings — A turns one on / off (applies at the next start)").size(20.0).color(TEXT));
        ui.add_space(8.0);
        let Some(g) = self.game.clone() else { return };
        let path = g.root.join("recet.ini");
        let mut ini = Ini::load(&path).unwrap_or_default();
        let mut changed = false;
        egui::ScrollArea::vertical().show(ui, |ui| {
            use rml_core::recetini::{PadLayout, PAD_RECOMMENDED_TEXT};
            ui.label(egui::RichText::new("Controller").size(17.0).color(DIM));
            let lay = ini.pad_layout();
            let (title, sub) = match lay {
                PadLayout::Recommended => ("●  Recommended buttons", PAD_RECOMMENDED_TEXT.to_string()),
                PadLayout::Stock => ("○  Recommended buttons", "off: the game's own (pause on LB, no skills on the pad)".to_string()),
                PadLayout::Custom => ("○  Recommended buttons", "off: your own layout from the original tool (A = replace it)".to_string()),
            };
            let r = row(ui, title, Some(&sub), lay == PadLayout::Recommended);
            if focus_first {
                r.request_focus();
            }
            if ui.memory(|m| m.has_focus(r.id)) {
                r.scroll_to_me(None);
            }
            if r.clicked() {
                ini.set_pad_layout(if lay == PadLayout::Recommended { PadLayout::Stock } else { PadLayout::Recommended });
                changed = true;
            }
            let mut group = "";
            for t in GAME_TOGGLES.iter() {
                if t.group != group {
                    group = t.group;
                    ui.label(egui::RichText::new(group).size(17.0).color(DIM));
                }
                let on = ini.toggle(t);
                let sub = match t.note {
                    Some(n) => format!("{}  ·  {n}", if on { "on" } else { "off" }),
                    None => (if on { "on" } else { "off" }).to_string(),
                };
                let r = row(ui, &format!("{}  {}", if on { "●" } else { "○" }, t.label), Some(&sub), on);
                if ui.memory(|m| m.has_focus(r.id)) {
                    r.scroll_to_me(None);
                }
                if r.clicked() {
                    ini.set_toggle(t, !on);
                    changed = true;
                }
            }
            ui.add_space(8.0);
            ui.label(egui::RichText::new("Handled by the mod loader instead:").size(17.0).color(DIM));
            for (what, where_) in SUPERSEDED {
                ui.label(egui::RichText::new(format!("{what} → {where_}")).size(16.0).color(DIM));
            }
            if row(ui, "Back", None, false).clicked() {
                self.gm.as_mut().unwrap().go(Screen::Home);
            }
        });
        if changed {
            if rml_core::steam::game_running() {
                self.status = "quit the game first (it rewrites recet.ini when it exits)".into();
            } else if let Err(e) = ini.save(&path) {
                self.status = format!("{e:#}");
            } else {
                self.status = "saved recet.ini".into();
            }
        }
    }

    /// First run (the downloaded binary double-clicked): one button does the whole install.
    fn gm_setup(&mut self, ui: &mut egui::Ui, focus_first: bool) {
        let found = self.game.as_ref().map(|g| g.root.display().to_string());
        let log = self.gm.as_ref().map(|g| g.setup_log.clone()).unwrap_or_default();
        if !log.is_empty() {
            for l in &log {
                ui.label(egui::RichText::new(l).size(19.0).color(TEXT));
            }
            ui.add_space(16.0);
            let close = row(ui, "Close", None, true);
            if focus_first {
                close.request_focus();
            }
            let full = row(ui, "Open the full launcher", Some("all mods, every setting"), false);
            if close.clicked() {
                ui.ctx().send_viewport_cmd(egui::ViewportCommand::Close);
            }
            if full.clicked() {
                self.gm = None;
            }
            return;
        }
        match &found {
            Some(p) => ui.label(egui::RichText::new(format!("Found Recettear: {p}")).size(19.0).color(OK)),
            None => ui.label(egui::RichText::new("Recettear wasn't found in your Steam libraries. Install it in Steam first.").size(19.0).color(WARN)),
        };
        ui.add_space(6.0);
        for l in [
            "This installs the mod loader and the mods: Display (widescreen 1280×800), Wardrobe,",
            "Free Camera, First Person, Unlock Menu and Rebalance + QoL (balance changes off),",
            "turns on the music-loop and low-refresh fixes, and adds “Recettear Mods” to Steam —",
            "open it in Game Mode (or Steam's Configuration Tool) to switch mods or play stock.",
        ] {
            ui.label(egui::RichText::new(l).size(19.0).color(TEXT));
        }
        ui.add_space(18.0);
        let busy = self.fetch_rx.is_some();
        let go = ui.add_enabled_ui(found.is_some() && !busy, |ui| row(ui, if busy { "Loading the mod list…" } else { "Install Recettear Mods" }, None, true)).inner;
        if focus_first {
            go.request_focus();
        }
        let skip = row(ui, "Skip — open the full launcher", None, false);
        if go.clicked() {
            let log = self.run_setup();
            if let Some(g) = self.gm.as_mut() {
                g.setup_log = log;
                g.focus_first = true;
            }
        }
        if skip.clicked() {
            self.gm = None;
        }
    }

    /// The whole install, step by step; each line reports one step.
    pub(crate) fn run_setup(&mut self) -> Vec<String> {
        let log = self.run_setup_steps();
        for l in &log {
            platform::log(&format!("setup: {l}"));
        }
        log
    }

    fn run_setup_steps(&mut self) -> Vec<String> {
        let mut log = Vec::new();
        let Some(g) = self.game.clone() else { return vec!["✗ Recettear not found".into()] };
        if rml_core::steam::game_running() {
            return vec!["✗ Recettear is running — quit it and try again".into()];
        }
        match self.proxy_installer().install(&g) {
            Ok(_) => log.push("✓ mod loader installed".into()),
            Err(e) => return vec![format!("✗ loader: {e:#}")],
        }
        self.proxy = self.detect_proxy();
        for id in DEFAULT_MODS {
            let have = self.manifest.get(id).map(|m| m.version.clone());
            let latest = self.latest_available(id);
            if let Some(h) = &have {
                if !latest.as_deref().is_some_and(|l| crate::newer(l, h)) {
                    continue; // installed, nothing newer (never a downgrade)
                }
            }
            self.do_install(id, latest.as_deref().unwrap_or(""), Default::default());
            let now = self.manifest.get(id).map(|m| m.version.clone());
            log.push(match (&have, &now) {
                (_, Some(v)) if now != have => format!("✓ {id} {v}"),
                _ => format!("✗ {id}: {}", self.status),
            });
        }
        if let Ok(true) = platform::write_default_cfg(&g) {
            self.loader_cfg = rml_core::cfg::KvFile::load(g.rml_loader_cfg()).unwrap_or_default();
            log.push("✓ handheld settings (screen size, pacing, power saver)".into());
        }
        if let Ok(msg) = platform::recommend_pad(&g) {
            if let Some(m) = msg {
                log.push(m);
            }
        }
        match platform::ensure_override(&g) {
            Ok(PrefixState::On) => log.push("✓ Proton told to load the mod loader".into()),
            Ok(PrefixState::NoPrefix) => log.push("! start Recettear once from Steam (Proton sets up on the first start), then use Recettear Mods".into()),
            Ok(_) => {}
            Err(e) => log.push(format!("✗ Proton override: {e:#}")),
        }
        match platform::config_tool_bytes().map(|b| g.install_config_tool(&b)) {
            Some(Ok(())) => log.push("✓ Steam's “Configuration Tool” now opens Recettear Mods (the original is kept)".into()),
            Some(Err(e)) => log.push(format!("✗ Configuration Tool: {e:#}")),
            None => {}
        }
        match platform::self_install() {
            Ok(p) => log.push(format!("✓ launcher installed ({})", p.display())),
            Err(e) => log.push(format!("✗ launcher copy: {e:#}")),
        }
        if let Ok(Some(_)) = platform::add_desktop_entry() {
            log.push("✓ menu entry “Recettear Mods”".into());
        }
        match platform::add_steam_shortcut() {
            Ok(_) => log.push(if platform::in_gamescope() || std::env::var_os("SteamDeck").is_some() || std::path::Path::new("/etc/steamos-release").exists() {
                "✓ added to Steam — Return to Gaming Mode: “Recettear Mods” is in your library (Non-Steam)".into()
            } else {
                "✓ added to Steam as “Recettear Mods” (shows after Steam restarts)".into()
            }),
            Err(e) => log.push(format!("✗ Steam shortcut: {e:#}")),
        }
        log
    }
}

/// Installed by the first-run setup (and the full launcher's "Install recommended mods").
/// Every mod we ship; rebalance's balance options are off by default in its own mod.toml (QoL on); hd-textures leaves
/// the pixel-art sprites alone unless asked; summoners stays off by itself without Fortune Summoners.
pub const DEFAULT_MODS: &[&str] = &["display", "wardrobe", "free-camera", "first-person", "unlock-menu", "rebalance",
                                     "wide-backgrounds", "hd-textures", "summoners"];

/// The setup screen opens when the downloaded copy (not the installed one) starts on Linux: a first install, or
/// a newer download that refreshes the loader and the launcher.  "Skip" opens the full launcher.
pub fn needs_setup() -> bool {
    !cfg!(windows) && !platform::running_installed()
}
