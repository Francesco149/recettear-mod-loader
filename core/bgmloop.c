// core/bgmloop.c — BGM loops under wine / Proton: no silent gap the length of the track.
//
// Retail loads each bgm/*.wav as a DirectMusic segment, SetRepeats(INFINITE) on the looping ones (all but
// treasure / fanfare / clear / staff) and plays it with PlaySegmentEx (track swap 0x499200).  Native DirectMusic
// loops it gaplessly.  wine's dmime (Proton Experimental 11, dlls/dmime/segment.c) gives a segment loaded from a
// wave file mtLength = 1 and loop points 0-0; on each repeat segment_state_play_chunk then derives the loop end
// from the wave's measured duration, and the next pass starts one full track length late: music, then silence as
// long as the track, then music (measured on the Deck: close.wav 48.4 s → 48 s of silence).  Two wine faults:
//   1. the segment's length is 1 tick and its loop points 0-0, so each repeat's start is derived from the wave's
//      measured duration;
//   2. each pass sends a wave pmsg = IDirectSoundBuffer_Play(buf, 0, 0, 0) on the segment's ONE buffer
//      (performance.c), delivered `latency` ahead.  If it lands while the previous pass still plays (its last mixer
//      period, or the whole tail when the first pass started late — measured 109 ms), Play is a no-op; the buffer
//      stops at its end and that pass is silent.  The next pass finds it stopped and plays → music / silence.
// Fixes: (1) explicit length + loop points (0, wave length) in music time on every looping BGM segment;
// (2) a hook on dsound's shared secondary-buffer Play: a non-looping Play on a BGM-sized buffer (≥ 1 MiB) that
// is still playing stops it, and every such Play rewinds to 0 first (native DirectMusic starts a wave pmsg from the
// wave's start; wine's buffer resumes where it was stopped: back at the title, retitle2010 went on from 43 s, and a
// resumed shop track ended its pass early → silence until the next).  At worst the first loop cuts the track's
// last ~0.1 s; later loops land within a mixer period.  SE buffers (smaller) are untouched.
//
// When: (1) once, on the first tick that sees DirectMusic init done (ready flag) — a per-tick poll, not a hook on the
//     track swap 0x499200 (mod.game.audio.override puts a Tier-2 hook there; a VA is Tier-1 xor Tier-2).  A track
//     already playing then keeps wine's own repeat path for that play; fix (2) still saves its loops;
// (2) at bring-up: a throwaway DirectSound object + 4 KiB buffer gives the vtable's Play (MinHook on the code).
// Music time: no tempo track in a wave segment → the performance's default 120 BPM × DMUS_PPQ 768 = 1536 ticks/s.
// Config: bgmloop=auto (default: wine only) | on | off.
#include <windows.h>
#include <stdint.h>
#include <string.h>

#include <dsound.h>

#include "MinHook.h"
#include "config.h"
#include "edition.h"
#include "executor.h"
#include "lockstep.h"
#include "loader_internal.h"

#define VA_AUDIO_READY 0x096430fcu   // DirectMusic init done (segments loaded)
#define VA_BGM_SEGS    0x09643038u   // IDirectMusicSegment8 *[21]
#define VA_BGM_NAMES   0x005d190cu   // const char *[21] ("bgm/retitle2010.wav", ...)
#define N_BGM          21
#define TICKS_PER_SEC  1536.0        // 120 BPM × 768 PPQ
#define BIG_BUFFER     (1u << 20)    // ≥ 1 MiB = BGM (the looping tracks are 4–40 MB; SEs and one-shot jingles < 1 MB)

// IDirectMusicSegment8 vtable slots (IUnknown 0-2, then GetLength 3, SetLength 4, GetRepeats 5, ...,
// SetLoopPoints 23, GetLoopPoints 24)
typedef HRESULT (__stdcall *seg_get_len)(void *, LONG *);
typedef HRESULT (__stdcall *seg_set_len)(void *, LONG);
typedef HRESULT (__stdcall *seg_get_rep)(void *, DWORD *);
typedef HRESULT (__stdcall *seg_set_lp)(void *, LONG, LONG);

static int g_done;

static int under_wine(void) {
    HMODULE nt = GetModuleHandleA("ntdll.dll");
    return nt && GetProcAddress(nt, "wine_get_version") != NULL;
}

// seconds of PCM in a RIFF/WAVE file (data bytes / block align / rate); 0 = unreadable
static double wav_seconds(const char *path) {
    HANDLE h = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    if (h == INVALID_HANDLE_VALUE) return 0;
    unsigned char hd[12], ck[8], fmt[16];
    DWORD got, rate = 0, align = 0, data = 0;
    if (!ReadFile(h, hd, 12, &got, NULL) || got != 12 || memcmp(hd, "RIFF", 4) || memcmp(hd + 8, "WAVE", 4)) {
        CloseHandle(h);
        return 0;
    }
    while (ReadFile(h, ck, 8, &got, NULL) && got == 8) {
        DWORD sz = ck[4] | ck[5] << 8 | ck[6] << 16 | (DWORD)ck[7] << 24, skip = sz + (sz & 1);
        if (!memcmp(ck, "fmt ", 4) && sz >= 16) {
            if (!ReadFile(h, fmt, 16, &got, NULL) || got != 16) break;
            rate = fmt[4] | fmt[5] << 8 | fmt[6] << 16 | (DWORD)fmt[7] << 24;
            align = fmt[12] | fmt[13] << 8;
            skip -= 16;
        } else if (!memcmp(ck, "data", 4)) {
            data = sz;
            break;
        }
        if (SetFilePointer(h, (LONG)skip, NULL, FILE_CURRENT) == INVALID_SET_FILE_POINTER) break;
    }
    CloseHandle(h);
    return rate && align && data ? (double)data / align / rate : 0;
}

static void fix_segments(void) {
    int fixed = 0, kept = 0;
    for (int i = 0; i < N_BGM; i++) {
        void *seg = ((void **)VA_BGM_SEGS)[i];
        const char *name = ((const char **)VA_BGM_NAMES)[i];
        if (!seg || !name) continue;
        void **vt = *(void ***)seg;
        LONG len = 0;
        DWORD rep = 0;
        if (FAILED(((seg_get_rep)vt[5])(seg, &rep)) || !rep) continue;          // one-shot: nothing to loop
        if (FAILED(((seg_get_len)vt[3])(seg, &len)) || len > 1) { kept++; continue; }  // a real length: leave it
        double s = wav_seconds(name);
        if (s <= 0) { ml_log("[bgmloop] %s: no length", name); continue; }
        LONG ticks = (LONG)(s * TICKS_PER_SEC + 0.5);
        HRESULT a = ((seg_set_len)vt[4])(seg, ticks), b = ((seg_set_lp)vt[23])(seg, 0, ticks);
        if (SUCCEEDED(a) && SUCCEEDED(b)) fixed++;
        else ml_log("[bgmloop] %s: SetLength %#lx SetLoopPoints %#lx", name, (unsigned long)a, (unsigned long)b);
    }
    ml_log("[bgmloop] %d looping BGM segment(s) given length + loop points (%d already had a length)", fixed, kept);
}

// ── (2) Play on a still-playing BGM buffer = restart ──
typedef HRESULT (__stdcall *dsb_play_fn)(IDirectSoundBuffer *, DWORD, DWORD, DWORD);
static dsb_play_fn g_play_orig;
static volatile LONG g_restarts;

static HRESULT __stdcall dsb_play(IDirectSoundBuffer *b, DWORD r1, DWORD prio, DWORD flags) {
    DSBCAPS caps;
    memset(&caps, 0, sizeof caps);
    caps.dwSize = sizeof caps;
    if (!(flags & DSBPLAY_LOOPING) && SUCCEEDED(IDirectSoundBuffer_GetCaps(b, &caps)) && caps.dwBufferBytes >= BIG_BUFFER) {
        DWORD st = 0;
        if (SUCCEEDED(IDirectSoundBuffer_GetStatus(b, &st)) && (st & DSBSTATUS_PLAYING) && !(st & DSBSTATUS_LOOPING)) {
            IDirectSoundBuffer_Stop(b);
            LONG n = InterlockedIncrement(&g_restarts);
            if (n <= 3) ml_log("[bgmloop] restart #%ld: a repeat landed while the last pass still played", (long)n);
        }
        IDirectSoundBuffer_SetCurrentPosition(b, 0);   // a wave pmsg starts the wave from 0 (wine: from where it stopped)
    }
    return g_play_orig(b, r1, prio, flags);
}

static void hook_dsound_play(void) {
    HMODULE ds = LoadLibraryA("dsound.dll");
    typedef HRESULT (WINAPI *create8_fn)(LPCGUID, IDirectSound8 **, IUnknown *);
    create8_fn create = ds ? (create8_fn)(void *)GetProcAddress(ds, "DirectSoundCreate8") : NULL;
    IDirectSound8 *d = NULL;
    IDirectSoundBuffer *b = NULL;
    void *fn = NULL;
    if (create && SUCCEEDED(create(NULL, &d, NULL)) &&
        SUCCEEDED(IDirectSound8_SetCooperativeLevel(d, GetDesktopWindow(), DSSCL_NORMAL))) {
        WAVEFORMATEX wf = { WAVE_FORMAT_PCM, 2, 44100, 44100 * 4, 4, 16, 0 };
        DSBUFFERDESC bd = { sizeof bd, 0, 4096, 0, &wf, { 0 } };
        if (SUCCEEDED(IDirectSound8_CreateSoundBuffer(d, &bd, &b, NULL))) fn = (*(void ***)b)[12];   // Play
    }
    if (b) IDirectSoundBuffer_Release(b);
    if (d) IDirectSound8_Release(d);
    MH_STATUS s = MH_Initialize();
    if (!fn || (s != MH_OK && s != MH_ERROR_ALREADY_INITIALIZED) ||
        MH_CreateHook(fn, (void *)dsb_play, (void **)&g_play_orig) != MH_OK || MH_EnableHook(fn) != MH_OK) {
        ml_log("[bgmloop] dsound buffer Play hook FAILED (fn %p): loops may skip a pass", fn);
        g_play_orig = NULL;
        return;
    }
    ml_log("[bgmloop] dsound buffer Play hooked at %p (restart a playing BGM buffer)", fn);
}

int bgmloop_restarts(void) { return (int)g_restarts; }

static void poll_ready(void *user) {
    (void)user;
    if (g_done || !*(volatile uint32_t *)VA_AUDIO_READY) return;
    g_done = 1;
    fix_segments();
}

void bgmloop_bringup(void) {
    const char *v = config_get_str("bgmloop", "auto");
    int on = !_stricmp(v, "auto") ? under_wine() : (!_stricmp(v, "on") || !strcmp(v, "1"));
    if (!on || !edition_known() || ls_active()) {   // lockstep: no extra DirectSound device / threads in a pinned run
        ml_log("[bgmloop] off (%s, %s%s)", v, edition_known() ? (under_wine() ? "wine" : "windows") : "unknown edition",
               ls_active() ? ", lockstep" : "");
        return;
    }
    hook_dsound_play();
    if (*(volatile uint32_t *)VA_AUDIO_READY) { g_done = 1; fix_segments(); }   // audio up before us: fix now
    else exec_on_frame_c(poll_ready, NULL);
    ml_log("[bgmloop] on (%s)", v);
}
