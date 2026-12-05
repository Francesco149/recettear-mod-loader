// core/pace.c — handheld pacing: low-refresh cap + powersave.  See pace.h.
#include <windows.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "pace.h"
#include "interp.h"
#include "config.h"
#include "lockstep.h"
#include "callsite.h"
#include "loader_internal.h"
#include "lua.h"
#include "lauxlib.h"

// retail's tick clock (openrecet docs/findings/winmain-and-bootstrap.md "Engine globals")
#define VA_CLOCK_FN   0x47be2fu       // the time source; one call site, in the tick 0x47be92
#define VA_PREV_MS    0x73de61cu      // prev_ms: time of the last tick (u32 ms)
#define VA_LEFT       0x73de624u      // leftover_thirds (1/3 ms) carried into the next tick
#define VA_SPEED_PEND 0x438ccdcu      // pending speed (latched into 0x438ccd8 at the next tick)
#define VA_THR_TABLE  0x5cbc58u       // speed -> tick length, thirds of a ms (0x32 = 16.67 ms)

enum { P_OFF = 0, P_AUTO = 1, P_FIXED = 2 };
static int    g_mode = P_AUTO, g_fixed;          // cfg pace
static int    g_cap;                             // cap in effect (Hz), 0 = none
static int    g_powersave;                       // 1 = sleep out the busy-wait
static int    g_dev, g_hooked;

// display model, from the game's real Presents: under gamescope (and any FIFO vsync) a Present blocks until a vblank
// and returns just after it, so the returns sit on the refresh grid.  period = the shortest return interval seen
// (a bucket with >= 3 samples: jitter), phase = a grid point locked onto those returns.
static double g_period, g_phase;                 // ms; 0 = unknown
static int    g_phase_ok;
static double g_last_ret;                        // the last blocking return (QPC ms)
static double g_target;                          // the vblank the last presented frame is for
#define NB 64
static int    g_hist[NB];                        // 1-s window: return intervals, 1 ms buckets (10..73 ms)
static double g_hsum[NB];                        // … and their sums (the period = the mean around the bucket)
static double g_win_t0;
static int    g_win_ticks, g_win_presents, g_win_blocking;
static double g_win_block;
static int    g_cand, g_cand_n;                  // a rate seen in consecutive windows
static int    g_last_ticks, g_last_presents, g_last_hz;
static double g_last_block;
static unsigned long long g_uncaps, g_caps, g_skipped;
static double g_slept_ms;
static double g_prev_block;                      // the last real Present's block (ms)
// probe (auto, capped): every PROBE_EVERY ms present probe_len() ticks in a row.  At cap = the display, the queue
// fills and the Presents block on a grid of 1000/cap; on a faster display they don't block, or block on a finer grid.
// (Presents issued just before a vblank at cap = display don't block either, so "no blocking" alone can't tell.)
#define PROBE_EVERY 8000.0
// enough Presents to overfill the swapchain queue (~2 frames, measured) at the cap's rate: 10 at 40 Hz, 32 at 55
static int probe_len(void) { return g_cap >= 59 ? 60 : (int)ceil(2.5 / (1.0 - g_cap / 60.0)) + 2; }
static double g_probe_t, g_probe_max, g_probe_last, g_probe_minint;
static int    g_probe_left;
static unsigned long long g_probes;
#define TRN 256                                  // per game Present: now, nominal t, next vblank, decision, block
static struct { double now, t, nv; float block; char d; } g_tr[TRN];
static unsigned g_ntr;

static double qpc_ms(void) {
    static LARGE_INTEGER f;
    LARGE_INTEGER c;
    if (!f.QuadPart) QueryPerformanceFrequency(&f);
    QueryPerformanceCounter(&c);
    return (double)c.QuadPart * 1000.0 / (double)f.QuadPart;
}

static int under_wine(void) {
    HMODULE nt = GetModuleHandleA("ntdll.dll");
    return nt && GetProcAddress(nt, "wine_get_version") != NULL;
}

static void parse_pace(const char *v) {
    if (!v || !v[0] || !_stricmp(v, "auto")) { g_mode = P_AUTO; g_fixed = 0; }
    else if (!_stricmp(v, "off") || !strcmp(v, "0")) { g_mode = P_OFF; g_fixed = 0; }
    else {
        int n = atoi(v);
        if (n >= 20 && n <= 59) { g_mode = P_FIXED; g_fixed = n; }
        else { g_mode = P_AUTO; g_fixed = 0; }
    }
}

static void set_cap(int hz, const char *why) {
    if (hz == g_cap) return;
    ml_log("[pace] cap %d -> %d Hz (%s; last window: %d ticks, %d presents, %.1f ms blocked)", g_cap, hz, why,
           g_last_ticks, g_last_presents, g_last_block);
    g_cap = hz;
    g_target = 0;
    g_probe_left = 0; g_probe_t = qpc_ms();
    if (hz) g_caps++; else g_uncaps++;
}

static void apply_mode(void) {
    g_cand = g_cand_n = 0;
    if (g_mode == P_FIXED) set_cap(g_fixed, "cfg");
    else if (g_mode == P_OFF) set_cap(0, "off");
    else if (g_cap) set_cap(0, "auto: re-detect");
}

// ── powersave: sleep out retail's busy-wait at the clock call (43k calls/s otherwise) ──
static int clock_pre(uint32_t *regs, void *u) {
    (void)regs; (void)u;
    if (!g_powersave || ls_active() || interp_active()) return 0;
    static LARGE_INTEGER f;
    LARGE_INTEGER c;
    if (!f.QuadPart) QueryPerformanceFrequency(&f);
    QueryPerformanceCounter(&c);
    // retail's now: (u32)(QPC * 1000 / QPF); keep the fraction for a sub-ms wait
    unsigned long long q = (unsigned long long)c.QuadPart * 1000ull;
    uint32_t now = (uint32_t)(q / (unsigned long long)f.QuadPart);
    double frac = (double)(q % (unsigned long long)f.QuadPart) / (double)f.QuadPart;
    uint32_t prev = *(volatile uint32_t *)VA_PREV_MS, left = *(volatile uint32_t *)VA_LEFT;
    uint32_t sp = *(volatile uint32_t *)VA_SPEED_PEND;
    uint32_t thr = sp < 5 ? ((volatile uint32_t *)VA_THR_TABLE)[sp] : 0x32;
    // the tick fires when now*3 - prev*3 + left >= thr  ->  wait = prev - now + (thr - left) / 3 - frac
    double wait = (double)(int32_t)(prev - now) + ((double)thr - (double)left) / 3.0 - frac;
    if (wait > 1.6 && wait < 200.0) {
        DWORD ms = (DWORD)(wait - 1.1);
        double t0 = qpc_ms();
        Sleep(ms);
        g_slept_ms += qpc_ms() - t0;
    }
    return 0;
}

static void hook_clock(void) {
    if (g_hooked) return;
    uintptr_t site = cs_unique_site(VA_CLOCK_FN);
    if (site && cs_add_c(site, clock_pre, NULL, NULL, -140)) g_hooked = 1;
    ml_log("[pace] clock site %s (powersave %d)", g_hooked ? "hooked" : "MISSING", g_powersave);
}

void pace_bringup(void) {
    parse_pace(config_get_str("pace", "auto"));
    const char *ps = config_get_str("powersave", "auto");
    g_powersave = !_stricmp(ps, "auto") ? under_wine() : (!_stricmp(ps, "on") || !strcmp(ps, "1"));
    g_win_t0 = qpc_ms();
    apply_mode();
    ml_log("[pace] pace %s (cap %d), powersave %d (%s)", g_mode == P_AUTO ? "auto" : g_mode == P_OFF ? "off" : "fixed",
           g_cap, g_powersave, under_wine() ? "wine" : "windows");
}

void pace_device(int up) {
    g_dev = up;
    g_phase_ok = 0; g_last_ret = 0; g_target = 0;
    if (up) hook_clock();
}

int pace_capped(void) { return g_cap; }

// the refresh period used for the cadence: the measured one when it belongs to the cap (auto), else 1000 / cap
static double cap_period(void) {
    if (g_period > 0 && fabs(1000.0 / g_period - g_cap) < 1.0) return g_period;
    return 1000.0 / g_cap;
}

// window end (1 s): the display's rate from the return intervals -> cap (auto: two windows in a row agree)
static void window_end(double now) {
    double secs = (now - g_win_t0) / 1000.0;
    g_last_ticks = (int)floor(g_win_ticks / secs + 0.5);
    g_last_presents = (int)floor(g_win_presents / secs + 0.5);
    g_last_block = g_win_block / secs;
    int hz = 0;
    for (int i = 0; i < NB; i++)
        if (g_hist[i] >= 3) {   // the shortest interval with 3+ samples = one refresh; its mean over i-1..i+1
            double tot = 0; int n = 0;
            for (int j = i > 0 ? i - 1 : 0; j <= i + 1 && j < NB; j++) { tot += g_hsum[j]; n += g_hist[j]; }
            g_period = tot / n;
            hz = (int)floor(1000.0 / g_period + 0.5);
            break;
        }
    g_last_hz = hz;
    int want = -1;
    if (g_mode == P_AUTO && !g_cap && g_win_blocking >= 10 && g_last_presents <= 57 && g_last_ticks <= 57)
        want = g_last_presents < 20 ? 20 : g_last_presents;   // uncapped + throttled: every tick presents, so the
                                                              // display's rate IS the present rate (exact)
    else if (g_mode == P_AUTO && g_cap && g_win_blocking >= 10 && g_last_ticks <= 57 && g_last_presents < g_cap - 1)
        want = g_last_presents < 20 ? 20 : g_last_presents;   // capped, and still throttled (the sim slows): the
                                                              // display went slower than the cap; it takes what it shows
    if (want >= 0) {
        if (want == g_cap) g_cand = g_cand_n = 0;
        else {
            if (g_cand_n && abs(want - g_cand) <= 1) g_cand_n++; else { g_cand = want; g_cand_n = 1; }
            if (g_cand_n >= 2) { set_cap(want, want ? "auto: display presents slower than 60" : "auto: display back at 60+"); g_cand = g_cand_n = 0; }
        }
    }
    memset(g_hist, 0, sizeof g_hist); memset(g_hsum, 0, sizeof g_hsum);
    g_win_t0 = now; g_win_ticks = g_win_presents = g_win_blocking = 0; g_win_block = 0;
}

// Capped: show this tick's frame only if it is the last tick before the next vblank that has no frame yet.  Its
// Present then blocks < 1 tick (+1 ms jitter), which retail's loop absorbs (the tick grid holds while render + block
// < 2 ticks: leftover = delta % tick).  A Present right after a vblank would block a whole refresh instead, and a
// loop locked that way (every tick late, every tick "the last before the vblank") is broken by skipping the tick
// after a long block.
int pace_skip_present(void) {
    if (!g_dev || ls_active()) return 0;
    double now = qpc_ms();
    g_win_ticks++;
    if (now - g_win_t0 >= 1000.0) window_end(now);
    if (!g_cap) return 0;
    double P = cap_period();
    if (!g_phase_ok) {   // no blocking Present seen yet (a fixed cap on a display that never blocks): plain cadence
        if (now < g_target - 2.0) { g_skipped++; return 1; }
        g_target = (now - g_target > P) ? now + P : g_target + P;
        return 0;
    }
    uint32_t sp = *(volatile uint32_t *)VA_SPEED_PEND;
    double tick = (sp < 5 ? ((volatile uint32_t *)VA_THR_TABLE)[sp] : 0x32) / 3.0;
    // the tick's nominal time on retail's grid (prev_ms - leftover / 3), for the trace: now - t = how late it runs
    uint32_t prev = *(volatile uint32_t *)VA_PREV_MS, left = *(volatile uint32_t *)VA_LEFT;
    double t = now - (double)(uint32_t)((uint32_t)(unsigned long long)now - prev) - (now - floor(now)) - left / 3.0;
    if (t > now || now - t > 4 * tick) t = now;                      // not on the grid (lockstep / just resumed)
    double nv = g_phase + ceil((now + 0.5 - g_phase) / P) * P;       // the next vblank (from now: one already past
                                                                     // the nominal time can't take a frame)
    if (g_probe_left > 0) return 0;                                  // probing: every tick presents
    if (g_mode == P_AUTO && now - g_probe_t >= PROBE_EVERY) {
        g_probe_left = probe_len(); g_probe_max = 0; g_probe_last = 0; g_probe_minint = 1e9; g_probes++;
        return 0;
    }
    unsigned ti = g_ntr++ % TRN;
    g_tr[ti].now = now; g_tr[ti].t = t; g_tr[ti].nv = nv; g_tr[ti].block = -1;
    // lock breaker: this tick follows a Present that blocked most of a tick, so it runs late; presenting it would
    // block again (55 Hz: 11 vblanks per 12 ticks — late ticks kept passing the test below, 55 ticks/s)
    if (g_prev_block > tick * 0.6) { g_prev_block = 0; g_skipped++; g_tr[ti].d = 'L'; return 1; }
    if (nv <= g_target + 1.0) { g_skipped++; g_tr[ti].d = 'Q'; return 1; }   // a frame is already queued for it
    if (now + tick < nv - 1.0) { g_skipped++; g_tr[ti].d = 'N'; return 1; }  // a later tick still makes it
    g_tr[ti].d = 'P';
    g_target = nv;
    return 0;
}

void pace_present_done(double ms) {
    double now = qpc_ms();
    g_prev_block = ms;
    if (g_ntr && g_tr[(g_ntr - 1) % TRN].d == 'P') g_tr[(g_ntr - 1) % TRN].block = (float)ms;
    g_win_presents++;
    g_win_block += ms;
    if (g_probe_left > 0) {
        if (ms > g_probe_max) g_probe_max = ms;
        if (ms >= 1.5) { if (g_probe_last > 0 && now - g_probe_last < g_probe_minint) g_probe_minint = now - g_probe_last; g_probe_last = now; }
        if (--g_probe_left == 0) {
            g_probe_t = now;
            int phz = g_probe_minint < 1e8 ? (int)floor(1000.0 / g_probe_minint + 0.5) : 0;
            if (g_probe_max < 1.5) set_cap(0, "auto: probe, Presents on every tick did not block");
            else if (phz >= 58) set_cap(0, "auto: probe, the display refreshes at 60+");
            else if (phz > g_cap + 1) set_cap(phz, "auto: probe, the display refreshes faster than the cap");
        }
    }
    if (ms < 1.5) return;                       // returned at once: no vblank information
    g_win_blocking++;
    if (g_last_ret > 0) {
        double iv = now - g_last_ret;
        if (iv >= 10.0 && iv < 10.0 + NB) { g_hist[(int)(iv - 10.0)]++; g_hsum[(int)(iv - 10.0)] += iv; }
    }
    g_last_ret = now;
    double P = g_cap ? cap_period() : (g_period > 0 ? g_period : 1000.0 / 60);
    if (!g_phase_ok) { g_phase = now; g_phase_ok = 1; return; }
    double pred = g_phase + floor((now - g_phase) / P + 0.5) * P, err = now - pred;
    if (fabs(err) > P * 0.25) g_phase = now; else g_phase = pred + err * 0.1;
}

// ── Lua ──
static int l_pace(lua_State *L) {
    lua_newtable(L);
#define N(k, v) (lua_pushnumber(L, (lua_Number)(v)), lua_setfield(L, -2, k))
    lua_pushstring(L, g_mode == P_AUTO ? "auto" : g_mode == P_OFF ? "off" : "fixed"); lua_setfield(L, -2, "mode");
    N("cap", g_cap); N("fixed", g_fixed); N("ticks", g_last_ticks); N("presents", g_last_presents);
    N("block_ms", g_last_block); N("display_hz", g_last_hz); N("period", g_period); N("uncaps", g_uncaps);
    N("caps", g_caps); N("skipped", g_skipped); N("slept_ms", g_slept_ms); N("probes", g_probes);
    lua_pushboolean(L, g_powersave); lua_setfield(L, -2, "powersave");
    lua_pushboolean(L, g_hooked); lua_setfield(L, -2, "hooked");
#undef N
    return 1;
}
static int l_pace_set(lua_State *L) {
    luaL_checktype(L, 1, LUA_TTABLE);
    lua_getfield(L, 1, "pace");
    if (lua_isnumber(L, -1)) { char b[16]; _snprintf(b, sizeof b, "%d", (int)lua_tointeger(L, -1)); parse_pace(b); apply_mode(); }
    else if (lua_isstring(L, -1)) { parse_pace(lua_tostring(L, -1)); apply_mode(); }
    lua_pop(L, 1);
    lua_getfield(L, 1, "powersave");
    if (!lua_isnil(L, -1)) g_powersave = lua_toboolean(L, -1);
    lua_pop(L, 1);
    ml_log("[pace] set: mode %d fixed %d cap %d powersave %d", g_mode, g_fixed, g_cap, g_powersave);
    lua_pushboolean(L, 1);
    return 1;
}

// pace_trace([n]) -> "now t nv decision block" lines, the last n (<= 256) capped decisions, times relative to the first
static int l_pace_trace(lua_State *L) {
    unsigned n = (unsigned)luaL_optinteger(L, 1, 64), have = g_ntr < TRN ? g_ntr : TRN;
    if (n > have) n = have;
    luaL_Buffer b; luaL_buffinit(L, &b);
    double t0 = n ? g_tr[(g_ntr - n) % TRN].now : 0;
    for (unsigned i = g_ntr - n; i != g_ntr; i++) {
        char line[96];
        const typeof(g_tr[0]) *r = &g_tr[i % TRN];
        _snprintf(line, sizeof line, "%8.2f %8.2f %8.2f %c %6.2f\n", r->now - t0, r->t - t0, r->nv - t0, r->d,
                  (double)r->block);
        luaL_addstring(&b, line);
    }
    luaL_pushresult(&b);
    return 1;
}

void pace_push_lua(lua_State *L) {
    lua_pushcfunction(L, l_pace_trace); lua_setfield(L, -2, "pace_trace");
    lua_pushcfunction(L, l_pace);     lua_setfield(L, -2, "pace");
    lua_pushcfunction(L, l_pace_set); lua_setfield(L, -2, "pace_set");
}
