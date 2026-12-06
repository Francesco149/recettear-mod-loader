//! Gamepad input for the Game Mode screen (Linux): every `/dev/input/event*` device with a south face button,
//! read raw (evdev structs; no udev / SDL link), turned into a few navigation events.  Under Steam's Game Mode the
//! Deck's controls reach a non-Steam shortcut as Steam Input's virtual pad; a USB / Bluetooth pad works the same.
//! Elsewhere (Windows) `start` returns a receiver that never fires — keyboard / mouse / touch still work.

use std::sync::mpsc::{channel, Receiver, Sender};

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
#[allow(dead_code)] // X / Y / L1 / R1 / Select: read, not bound yet; none constructed off Linux
pub enum Pad {
    Up,
    Down,
    Left,
    Right,
    A,
    B,
    X,
    Y,
    L1,
    R1,
    Start,
    Select,
}

/// Start the reader; `wake` is called after each event (request a repaint).
pub fn start(wake: impl Fn() + Send + Sync + 'static) -> Receiver<Pad> {
    let (tx, rx) = channel();
    #[cfg(target_os = "linux")]
    linux::spawn(tx, std::sync::Arc::new(wake));
    #[cfg(not(target_os = "linux"))]
    {
        let _ = (tx, wake);
    }
    rx
}

#[allow(dead_code)]
fn send(tx: &Sender<Pad>, p: Pad) -> bool {
    tx.send(p).is_ok()
}

#[cfg(target_os = "linux")]
mod linux {
    use super::{send, Pad};
    use std::collections::HashSet;
    use std::fs::File;
    use std::io::Read;
    use std::os::fd::AsRawFd;
    use std::sync::mpsc::Sender;
    use std::sync::{Arc, Mutex};
    use std::time::{Duration, Instant};

    const EV_KEY: u16 = 0x01;
    const EV_ABS: u16 = 0x03;
    const BTN_SOUTH: u16 = 0x130;
    const BTN_EAST: u16 = 0x131;
    const BTN_NORTH: u16 = 0x133;
    const BTN_WEST: u16 = 0x134;
    const BTN_TL: u16 = 0x136;
    const BTN_TR: u16 = 0x137;
    const BTN_SELECT: u16 = 0x13a;
    const BTN_START: u16 = 0x13b;
    const BTN_DPAD_UP: u16 = 0x220;
    const BTN_DPAD_DOWN: u16 = 0x221;
    const BTN_DPAD_LEFT: u16 = 0x222;
    const BTN_DPAD_RIGHT: u16 = 0x223;
    const ABS_X: u16 = 0x00;
    const ABS_Y: u16 = 0x01;
    const ABS_HAT0X: u16 = 0x10;
    const ABS_HAT0Y: u16 = 0x11;

    // _IOC(dir=2 read, type 'E', nr, size)
    fn ioc_read(nr: u64, size: u64) -> u64 {
        (2 << 30) | (size << 16) | ((b'E' as u64) << 8) | nr
    }

    fn has_south_button(f: &File) -> bool {
        let mut bits = [0u8; 96]; // KEY_MAX 0x2ff → 768 bits
        let req = ioc_read(0x20 + EV_KEY as u64, bits.len() as u64); // EVIOCGBIT(EV_KEY)
        let r = unsafe { libc::ioctl(f.as_raw_fd(), req as _, bits.as_mut_ptr()) };
        r > 0 && bits[(BTN_SOUTH / 8) as usize] & (1 << (BTN_SOUTH % 8)) != 0
    }

    /// (min, max) of an absolute axis (EVIOCGABS).
    fn abs_range(f: &File, code: u16) -> Option<(i32, i32)> {
        let mut info = [0i32; 6]; // value, min, max, fuzz, flat, resolution
        let req = ioc_read(0x40 + code as u64, 24);
        let r = unsafe { libc::ioctl(f.as_raw_fd(), req as _, info.as_mut_ptr()) };
        (r >= 0 && info[2] > info[1]).then_some((info[1], info[2]))
    }

    pub fn spawn(tx: Sender<Pad>, wake: Arc<dyn Fn() + Send + Sync>) {
        let open: Arc<Mutex<HashSet<String>>> = Arc::default();
        std::thread::spawn(move || loop {
            if let Ok(rd) = std::fs::read_dir("/dev/input") {
                for e in rd.flatten() {
                    let path = e.path();
                    let name = path.to_string_lossy().into_owned();
                    if !name.contains("/event") || open.lock().unwrap().contains(&name) {
                        continue;
                    }
                    let f = match File::open(&path) {
                        Ok(f) => f,
                        Err(e) => {
                            if open.lock().unwrap().insert(name.clone()) {
                                crate::platform::log(&format!("pad: {name}: can't open ({e})"));
                            }
                            continue;
                        }
                    };
                    if !has_south_button(&f) {
                        crate::platform::log(&format!("pad: {name}: not a gamepad"));
                        open.lock().unwrap().insert(name); // not a pad: don't re-probe
                        continue;
                    }
                    open.lock().unwrap().insert(name.clone());
                    crate::platform::log(&format!("pad: {name}: gamepad, reading"));
                    let (tx, wake, open) = (tx.clone(), wake.clone(), open.clone());
                    std::thread::spawn(move || {
                        read_device(f, &tx, &*wake);
                        open.lock().unwrap().remove(&name); // unplugged: re-probe later
                    });
                }
            }
            std::thread::sleep(Duration::from_secs(2));
        });
    }

    fn read_device(mut f: File, tx: &Sender<Pad>, wake: &(dyn Fn() + Send + Sync)) {
        let sx = abs_range(&f, ABS_X);
        let sy = abs_range(&f, ABS_Y);
        // stick: a direction fires on entering the outer 60 %, then repeats while held
        let mut stick: Option<(Pad, Instant, bool)> = None;
        let (mut x, mut y) = (0.0f32, 0.0f32);
        let mut buf = [0u8; 24];
        loop {
            if f.read_exact(&mut buf).is_err() {
                return;
            }
            let typ = u16::from_ne_bytes([buf[16], buf[17]]);
            let code = u16::from_ne_bytes([buf[18], buf[19]]);
            let val = i32::from_ne_bytes([buf[20], buf[21], buf[22], buf[23]]);
            let ev = match (typ, code) {
                (EV_KEY, _) if val == 1 => match code {
                    BTN_SOUTH => Some(Pad::A),
                    BTN_EAST => Some(Pad::B),
                    BTN_NORTH => Some(Pad::X),
                    BTN_WEST => Some(Pad::Y),
                    BTN_TL => Some(Pad::L1),
                    BTN_TR => Some(Pad::R1),
                    BTN_START => Some(Pad::Start),
                    BTN_SELECT => Some(Pad::Select),
                    BTN_DPAD_UP => Some(Pad::Up),
                    BTN_DPAD_DOWN => Some(Pad::Down),
                    BTN_DPAD_LEFT => Some(Pad::Left),
                    BTN_DPAD_RIGHT => Some(Pad::Right),
                    _ => None,
                },
                (EV_ABS, ABS_HAT0X) => match val {
                    v if v < 0 => Some(Pad::Left),
                    v if v > 0 => Some(Pad::Right),
                    _ => None,
                },
                (EV_ABS, ABS_HAT0Y) => match val {
                    v if v < 0 => Some(Pad::Up),
                    v if v > 0 => Some(Pad::Down),
                    _ => None,
                },
                (EV_ABS, ABS_X) | (EV_ABS, ABS_Y) => {
                    let r = if code == ABS_X { sx } else { sy };
                    if let Some((lo, hi)) = r {
                        let n = (2.0 * (val - lo) as f32 / (hi - lo) as f32) - 1.0;
                        if code == ABS_X { x = n } else { y = n }
                    }
                    let dir = if x.abs() < 0.6 && y.abs() < 0.6 {
                        None
                    } else if x.abs() > y.abs() {
                        Some(if x < 0.0 { Pad::Left } else { Pad::Right })
                    } else {
                        Some(if y < 0.0 { Pad::Up } else { Pad::Down })
                    };
                    match (dir, stick) {
                        (None, _) => {
                            stick = None;
                            None
                        }
                        (Some(d), Some((cur, t, repeated))) if d == cur => {
                            let gap = if repeated { 120 } else { 400 };
                            if t.elapsed() >= Duration::from_millis(gap) {
                                stick = Some((d, Instant::now(), true));
                                Some(d)
                            } else {
                                None
                            }
                        }
                        (Some(d), _) => {
                            stick = Some((d, Instant::now(), false));
                            Some(d)
                        }
                    }
                }
                _ => None,
            };
            if let Some(p) = ev {
                if !send(tx, p) {
                    return;
                }
                wake();
            }
        }
    }
}
