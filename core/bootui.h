// core/bootui.h — the loader's own screens while the game starts: the loading screen, and the first-time mod setup
// screens (consent, progress, failure) that used to be Win32 message boxes.
//
// Everything is drawn in the GAME'S OWN WINDOW (no second window: gamescope on the Steam Deck shows one window per
// game, and an exclusive-fullscreen game hides anything else):
//   - before the device exists (bring-up, inside the game's first Direct3DCreate8): GDI, one off-screen picture blitted
//     to the window.  The setup screens run here, as a modal loop on the game's main thread: mouse / touch, keyboard and
//     any XInput pad.
//   - from CreateDevice to the game's first BeginScene: the same picture copied to the back buffer and presented
//     (CopyRects: no device state touched), refreshed from the wrapper's CreateTexture while the game loads.
// The game's window procedure is subclassed once (bootui_open) and passes everything through when no screen is up.
//
// rml_loader.cfg `bootscreen = 0` (and lockstep runs) turn the loading screen off; the setup screens stay.
// Timing: every status change logs "[boot] +N ms: …" (N = since the DLL attached).
#ifndef RML_BOOTUI_H
#define RML_BOOTUI_H

#ifdef __cplusplus
extern "C" {
#endif

void bootui_attach(void);                 // DllMain: the clock's zero (nothing else)
void bootui_mark(const char *fmt, ...);   // "[boot] +N ms: …" in rml.log

// Bring-up (main thread).  splash = 1: paint the loading screen now and keep it up until the game's first frame.
void bootui_open(int splash);
void bootui_status(const char *fmt, ...); // the loading screen's line (+ a mark); repaints
void bootui_resized(void);                // the window changed size (gfx_bringup): repaint at the new size
void bootui_close(void);                  // give the window back now (safe boot / passthrough)

// First-time mod setup (bring-up, before the device).  Modal.
typedef struct {
    const char *title;     // the mod's display name
    const char *id;        // its folder name
    const char *version;   // "" = unknown
    const char *authors;   // "" = unknown
    const char *folder;    // where it lives
    const char *summary;   // what the mod says its setup does
} BootAsk;
int  bootui_ask(const BootAsk *q);                          // 1 = run the setup, 0 = not now
void bootui_progress_open(const char *title);               // "Setting up …"
void bootui_progress(double frac, const char *text);        // frac < 0 = keep; text NULL = keep
void bootui_progress_close(void);
void bootui_note(const char *title, const char *body);      // a failure, one OK button

// Device phase (d3d8_wrap.c).
void bootui_device(void *dev8);           // CreateDevice succeeded: show the picture through the device
void bootui_pulse(void);                  // the game is loading (a wrapper call): animate, at most ~10 times a second
void bootui_first_scene(void);            // the game's first BeginScene: the loading screen ends
int  bootui_active(void);

#ifdef __cplusplus
}
#endif
#endif
