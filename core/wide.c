// core/wide.c — widescreen: projection aspect, 2D remap (stretch / centre + clip / HUD anchors), 3D→2D markers.
// See wide.h; the anchor table format is in profiles/en-1.108/hud.txt.
#include <windows.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>

#include "wide.h"
#include "gfx.h"
#include "assets.h"
#include "callsite.h"
#include "config.h"
#include "loader_internal.h"
#include "widebg.h"

#define VA_PERSPECTIVE 0x4a3ee8u   // D3DXMatrixPerspectiveFovRH(out, fovy, aspect, zn, zf), stdcall
#define VA_PROJECT     0x490d29u   // world → 640×480 virtual (out[0..2]), cdecl; sole caller 0x490c78

enum { PT_POINTLIST = 1, PT_LINELIST, PT_LINESTRIP, PT_TRIANGLELIST, PT_TRIANGLESTRIP, PT_TRIANGLEFAN };
enum { A_CENTRE = 'C', A_STRETCH = 'S', A_LEFT = 'L', A_RIGHT = 'R', A_COVER = 'F', A_EXTEND = 'X', A_ONCOVER = 'Z', A_PROP = 'P', A_NEAR = 'N', A_WIDEN = 'W' };
enum { BG_AUTO, BG_PILLAR, BG_COVER, BG_STRETCH };

static int   g_on;
static float g_vw, g_h;      // retail's view (game px): view_w × game_h
static float g_ox, g_sx;     // centre offset, full-width stretch
static char  g_force;        // mod.screen.anchor: the side of every non-full quad drawn while set (0 = the table decides)
static float g_hud = 1.0f;   // HUD anchors: fraction of the margin to move (hud= %)
static int   g_clip = 1;     // clip centred 2D to the 4:3 column (clip2d=)
static int   g_fullbg;       // full-width pictures: BG_* (fullbg=)
static int   g_extend;       // this draw has quads to extend (A_EXTEND): wide_remap rebuilds the buffer
static int   g_covered;      // a picture was drawn zoomed (cover) this frame: Z quads follow its mapping
static const char *g_covered_path;   // … its texture path
static int   g_fvf_rhw, g_uv_off;
static int   g_target_game;  // the current target is game-sized (back buffer / scene RT)
static int   g_tex_kind;     // 0 none, 1 render target, 2 small (≤ 16 px: solid fills), 3 image
static const void *g_tex;
static float g_tex_w, g_tex_h;
static int   g_need_clear;   // a pillarboxed full-screen picture: clear the margins before drawing it
static int   g_widened;      // this frame drew a picture with side strips (the table rules then apply in any fullbg mode)
static int   g_margins_used; // this frame drew into the margins (3D, a stretched or anchored quad): a full-screen
                             // picture now is an overlay (pause_bg_rete.tga over the scene RT) — keep what is there
static const char *g_tex_path;
static uint8_t *g_buf; static size_t g_cap;
static uint32_t g_census[8];  // 0 RHW UP draws, 2/3 RHW VB draws, 4 stretched, 5 centred, 6 off-target, 7 markers, 1 anchored
static uint32_t g_frames;

// ── HUD anchor rules ────────────────────────────────────────────────────────
#define MAX_RULES 256
#define MAX_GROUPS 64
typedef struct { int group; char side, key, keyy, abs, slide; char tex[80], on[80]; float x0, y0, x1, y1; } rule_t;
static rule_t g_rule[MAX_RULES];
static int    g_nrule;
static char   g_gname[MAX_GROUPS][24];
static int    g_ngroup;
static uint8_t g_gkeyed[MAX_GROUPS];            // the group has key rules
static uint8_t g_ghit[2][MAX_GROUPS];           // [cur/prev frame] a key rule matched
static float   g_gdy[2][MAX_GROUPS];            // … at this vertical offset from its rect (a widget sliding in)
static int    g_cur;
static uint8_t g_rule_tex[MAX_RULES];           // per rule: the bound texture matches (recomputed on SetTexture)
extern const char rml_hud_default[];

static int glob(const char *p, const char *s) {   // '*' any run, '#' one digit
    if (!s) return 0;
    while (*p) {
        if (*p == '*') {
            while (*p == '*') p++;
            if (!*p) return 1;
            for (; *s; s++) if (glob(p, s)) return 1;
            return 0;
        }
        if (*p == '#' ? !(*s >= '0' && *s <= '9') : *p != *s) return 0;
        p++; s++;
    }
    return *s == 0;
}

static void parse_rules(const char *txt, const char *src) {
    int n0 = g_nrule;
    for (const char *l = txt; l && *l; ) {
        const char *e = strchr(l, '\n');
        char line[256]; size_t k = e ? (size_t)(e - l) : strlen(l);
        if (k >= sizeof line) k = sizeof line - 1;
        memcpy(line, l, k); line[k] = 0;
        l = e ? e + 1 : NULL;
        for (char *c = line; *c; c++)   // a comment: '#' at the start or after a blank ('#' inside a path = a digit)
            if (*c == '#' && (c == line || c[-1] == ' ' || c[-1] == '\t')) { *c = 0; break; }
        char g[24], side[4], tex[80], kw[96] = ""; float x0, y0, x1, y1;
        if (sscanf(line, "%23s %3s %79s %f %f %f %f %95s", g, side, tex, &x0, &y0, &x1, &y1, kw) < 7) continue;
        if (g_nrule >= MAX_RULES) break;
        int gi = 0;
        while (gi < g_ngroup && strcmp(g_gname[gi], g)) gi++;
        if (gi == g_ngroup) { if (g_ngroup >= MAX_GROUPS) continue; strcpy(g_gname[g_ngroup++], g); }
        rule_t *r = &g_rule[g_nrule++];
        r->group = gi; r->side = (char)(side[0] & ~0x20);
        if (r->side != A_LEFT && r->side != A_RIGHT && r->side != A_STRETCH && r->side != A_COVER &&
            r->side != A_EXTEND && r->side != A_ONCOVER && r->side != A_PROP && r->side != A_NEAR) r->side = A_CENTRE;
        for (int i = 0; tex[i]; i++) tex[i] = tex[i] == '\\' ? '/' : (char)(tex[i] | ((tex[i] >= 'A' && tex[i] <= 'Z') ? 0x20 : 0));
        snprintf(r->tex, sizeof r->tex, "%s", tex);
        r->x0 = x0; r->y0 = y0; r->x1 = x1; r->y1 = y1;
        r->on[0] = 0;   // Z: on:PATTERN = only when the zoomed picture this frame is that texture
        if (!strncmp(kw, "on:", 3)) { snprintf(r->on, sizeof r->on, "%s", kw + 3); kw[0] = 0; }
        r->key = (!strcmp(kw, "key") || !strcmp(kw, "keyy") || !strcmp(kw, "keys")) && strcmp(tex, "*");
        r->slide = r->key && !strcmp(kw, "keys");   // a key that slides in sideways from beyond its edge (menu plates)
        r->keyy = r->key && !strcmp(kw, "keyy");
        r->abs = !strcmp(kw, "abs");   // a follower in absolute coordinates (keys at many y: a list of plates)   // the key's y must match too (a widget that never slides)
        if (r->key) g_gkeyed[gi] = 1;
    }
    ml_log("[wide] HUD table %s: %d rule(s)", src, g_nrule - n0);
}

static void load_rules(void) {
    g_nrule = g_ngroup = 0;
    memset(g_gkeyed, 0, sizeof g_gkeyed);
    char p[MAX_PATH];
    snprintf(p, sizeof p, "%srml_hud.txt", g_gamedir);
    FILE *f = fopen(p, "rb");
    if (f) {   // a local table replaces the built-in one (iteration without a rebuild)
        static char buf[65536];
        size_t n = fread(buf, 1, sizeof buf - 1, f); fclose(f); buf[n] = 0;
        parse_rules(buf, "rml_hud.txt");
    } else parse_rules(rml_hud_default, "built-in");
}

// ── per-frame 2D inventory (mod.screen.draws) ───────────────────────────────
#define MAX_INV 4096
static wide_draw_t g_inv[2][MAX_INV];
static int g_ninv[2];

int wide_draws(const wide_draw_t **out) { *out = g_inv[g_cur ^ 1]; return g_ninv[g_cur ^ 1]; }

int wide_active(void) { return g_on; }

int wide_take_clear(long rects[8]) {
    if (!g_need_clear) return 0;
    g_need_clear = 0;
    long l = (long)g_ox, r = (long)(g_ox + g_vw);
    rects[0] = 0; rects[1] = 0; rects[2] = l; rects[3] = (long)g_h;
    rects[4] = r; rects[5] = 0; rects[6] = g_gfx.game_w; rects[7] = (long)g_h;
    return 2;
}

static int pre_persp(uint32_t *regs, void *user) {
    (void)user;
    if (!g_on) return 0;
    float *aspect = (float *)(uintptr_t)(regs[RML_R_ESP] + 8);
    if (fabsf(*aspect - 4.0f / 3.0f) < 1e-4f) *aspect = (float)g_gfx.game_w / (float)g_gfx.game_h;
    return 0;
}
static void post_project(uint32_t *regs, void *user) {
    (void)user;
    if (!g_on) return;
    float *out = *(float **)(uintptr_t)regs[RML_R_ESP];
    if (out) { out[0] = 320.0f + (out[0] - 320.0f) * g_sx; g_census[7]++; }
}

static int g_rules_loaded, g_nsites, g_oksites, g_okp;
static uintptr_t g_psite;

void wide_configure(void) {
    g_on = g_gfx.game_w > g_gfx.view_w;
    g_vw = (float)g_gfx.view_w; g_h = (float)g_gfx.game_h;
    g_ox = (float)(g_gfx.game_w - g_gfx.view_w) * 0.5f;
    g_sx = g_vw > 0 ? (float)g_gfx.game_w / g_vw : 1.0f;
    if (g_on && !g_rules_loaded) { load_rules(); g_rules_loaded = 1; }
    if (!g_on) { g_need_clear = 0; g_covered = 0; }
    ml_log("[wide] %s: aspect %.4f: view %dx%d in target %dx%d (offset %.1f, stretch %.4f); projection sites %d/%d, "
           "marker site 0x%08x %s; full-width images %s; hud %d%%; clip2d %d", g_on ? "ON" : "off",
           (double)g_gfx.game_w / g_gfx.game_h, g_gfx.view_w, g_gfx.game_h, g_gfx.game_w, g_gfx.game_h, (double)g_ox,
           (double)g_sx, g_oksites, g_nsites, (unsigned)g_psite, g_okp ? "ok" : "FAILED",
           (const char *[]){"auto", "pillarboxed", "cover", "stretched"}[g_fullbg], (int)(g_hud * 100 + 0.5f), g_clip);
}

void wide_set_opts(int fullbg, int hud, int clip) {
    if (fullbg >= 0 && fullbg <= BG_STRETCH) g_fullbg = fullbg;
    if (hud >= 0) g_hud = (float)(hud > 100 ? 100 : hud) / 100.0f;
    if (clip >= 0) g_clip = clip != 0;
}
int wide_fullbg(void) { return g_fullbg; }
int wide_hud(void) { return (int)(g_hud * 100 + 0.5f); }
int wide_parse_fullbg(const char *bg) {
    return !bg ? -1 : !_stricmp(bg, "stretch") ? BG_STRETCH : !_stricmp(bg, "cover") ? BG_COVER
         : !_stricmp(bg, "pillar") ? BG_PILLAR : !_stricmp(bg, "auto") ? BG_AUTO : -1;
}

void wide_install(void) {
    assets_install();
    int bg = wide_parse_fullbg(config_get_str("fullbg", "auto"));
    g_fullbg = bg < 0 ? BG_AUTO : bg;
    int hud = config_get_int("hud", 100);
    g_hud = (float)(hud < 0 ? 0 : hud > 100 ? 100 : hud) / 100.0f;
    g_clip = config_get_bool("clip2d", 1);
    // the hooks always go in (a no-op while the picture is 4:3), so the aspect can change live (mod.gfx.apply)
    uintptr_t sites[64];
    g_nsites = cs_find_calls(VA_PERSPECTIVE, sites, 64);
    for (int i = 0; i < g_nsites && i < 64; i++) g_oksites += cs_add_c(sites[i], pre_persp, NULL, NULL, -10) != 0;
    g_psite = cs_unique_site(VA_PROJECT);
    g_okp = g_psite && cs_add_c(g_psite, NULL, post_project, NULL, -10);
    wide_configure();
}

static uint32_t g_fvf, g_hist_fvf[16], g_hist_n[16][4];
void wide_hist(int kind) {   // census of every draw by (FVF / shader handle, call kind)
    if (!g_on) return;
    if (!g_fvf_rhw && g_target_game) g_margins_used = 1;   // 3D into the game target
    for (int i = 0; i < 16; i++) {
        if (g_hist_n[i][0] + g_hist_n[i][1] + g_hist_n[i][2] + g_hist_n[i][3] == 0) g_hist_fvf[i] = g_fvf;
        if (g_hist_fvf[i] == g_fvf) { g_hist_n[i][kind & 3]++; return; }
    }
}
void wide_set_fvf(uint32_t fvf) {
    g_fvf = fvf;
    g_fvf_rhw = (fvf & 0x0E) == 0x04 && !(fvf & 0xFFFF0000u) ? 1 : 0;
    g_uv_off = ((fvf >> 8) & 0xF) ? 16 + ((fvf & 0x40) ? 4 : 0) + ((fvf & 0x80) ? 4 : 0) : -1;
}
void wide_set_target(uint32_t w, uint32_t h) { g_target_game = w == (uint32_t)g_gfx.game_w && h == (uint32_t)g_gfx.game_h; }
void wide_set_texture(void *tex, int is_rt, uint32_t w, uint32_t h) {
    g_tex = tex; g_tex_w = (float)w; g_tex_h = (float)h;
    g_tex_kind = !tex ? 0 : is_rt ? 1 : (w <= 16 || h <= 16) ? 2 : 3;
    g_tex_path = g_tex_kind == 3 ? assets_path(tex) : NULL;
    for (int i = 0; i < g_nrule; i++)
        g_rule_tex[i] = !strcmp(g_rule[i].tex, "*") || (g_tex_path && glob(g_rule[i].tex, g_tex_path)) ||
                        (!strcmp(g_rule[i].tex, "@glyph") && g_tex_kind == 3 && !g_tex_path);   // generated text
}

// the rule for a quad (virtual bbox), or NULL.  Key rules: the texture's quad with this x-range and size (±3; any
// y: HUD widgets slide in vertically) → the group is live.  Other rules: the quad's centre inside the rect (shifted by the key's current vertical offset), while
// the group is live (this frame or the previous one; always for a group without keys).
#define MAX_PROP 8
static float g_prop[2][MAX_PROP];   // centres (virtual x) of the P quads drawn this frame / the previous one
static int   g_nprop[2];
static const rule_t *match(float x0, float y0, float x1, float y1) {
    float cx = (x0 + x1) * 0.5f, cy = (y0 + y1) * 0.5f;
    for (int i = 0; i < g_nrule; i++) {
        const rule_t *r = &g_rule[i];
        if (!g_rule_tex[i]) continue;
        if (r->key) {
            int xok = fabsf(x0 - r->x0) <= 3 && fabsf(x1 - r->x1) <= 3;
            if (r->slide)   // same size, at rest or anywhere on the way in from its side
                xok = fabsf((x1 - x0) - (r->x1 - r->x0)) <= 3 && (r->side == A_RIGHT ? x0 >= r->x0 - 3 : x0 <= r->x0 + 3);
            if (xok && fabsf((y1 - y0) - (r->y1 - r->y0)) <= 3 &&
                (!r->keyy || fabsf(y0 - r->y0) <= 3)) {
                g_ghit[g_cur][r->group] = 1;
                g_gdy[g_cur][r->group] = y0 - r->y0;
                return r;
            }
            continue;
        }
        float dy = 0;
        if (g_gkeyed[r->group]) {   // follow the key where it is now (this frame's, else the previous frame's)
            if (g_ghit[g_cur][r->group]) dy = g_gdy[g_cur][r->group];
            else if (g_ghit[g_cur ^ 1][r->group]) dy = g_gdy[g_cur ^ 1][r->group];
            else continue;
            if (r->abs) dy = 0;
        }
        if (cx < r->x0 || cx > r->x1 || cy - dy < r->y0 || cy - dy > r->y1) continue;
        return r;
    }
    return NULL;
}

// clip an axis-aligned quad (u linear in x) to [0, vw]; 0 = not clippable (left as is), 1 = clipped / inside,
// 2 = fully outside (collapsed)
static int clip_group(uint8_t *v, uint32_t n, uint32_t stride, float lo, float hi) {
    if (lo >= -0.5f && hi <= g_vw + 0.5f) return 1;
    if (hi <= 0.0f || lo >= g_vw) {
        for (uint32_t i = 0; i < n; i++) *(float *)(v + i * stride) = 0.0f;
        return 2;
    }
    if (g_uv_off < 0 || (uint32_t)g_uv_off + 8 > stride) return 0;
    float ulo = 0, uhi = 0; int slo = 0, shi = 0;
    for (uint32_t i = 0; i < n; i++) {
        float x = *(float *)(v + i * stride), u = *(float *)(v + i * stride + g_uv_off);
        if (x == lo) { if (slo && u != ulo) return 0; ulo = u; slo = 1; }
        else if (x == hi) { if (shi && u != uhi) return 0; uhi = u; shi = 1; }
        else return 0;   // a third x: not an axis-aligned quad
    }
    float a = lo < 0 ? 0 : lo, b = hi > g_vw ? g_vw : hi;
    for (uint32_t i = 0; i < n; i++) {
        float *x = (float *)(v + i * stride), *u = (float *)(v + i * stride + g_uv_off);
        float nx = *x == lo ? a : b;
        *u = ulo + (uhi - ulo) * (nx - lo) / (hi - lo);
        *x = nx;
    }
    return 1;
}

// ── A_WIDEN: a full-screen picture with side strips (widebg.h) ──────────────────────────────────────────────────
// The picture is centred; each strip is the picture's own vertices (colour / fade, winding) with x / u / v re-targeted
// onto the strip texture, queued for the D3D8 wrapper to draw after the picture (wide_take_strip).
#define MAX_STRIPS 4
typedef struct { void *tex; int prim; uint32_t n, nprim, stride; uint8_t v[6 * 64]; } strip_draw_t;
static strip_draw_t g_strip[MAX_STRIPS];
static int g_nstrip, g_strip_prim;
static void *g_strip_dev;
void wide_strip_device(void *dev8) { g_strip_dev = dev8; }
int wide_take_strip(void **tex, int *prim, uint32_t *nprim, const void **verts, uint32_t *stride) {
    if (!g_nstrip) return 0;
    strip_draw_t *d = &g_strip[--g_nstrip];
    *tex = d->tex; *prim = d->prim; *nprim = d->nprim; *verts = d->v; *stride = d->stride;
    return 1;
}
// returns 1 if every strip went in (else the margins need a clear)
static int widen_strips(const widebg_t *wb, const uint8_t *v, uint32_t n, uint32_t stride, float lo, float hi) {
    if (g_uv_off < 0 || (uint32_t)g_uv_off + 8 > stride || stride > 64 || n > 6) return 0;
    int rect[4];
    widebg_rect(wb, rect);
    // the picture's logical texture size (retail's slot; an HD replacement keeps it), for texel rows
    int *slot = g_tex_path ? assets_slot(g_tex_path) : NULL;
    float th = slot && slot[2] > 0 ? (float)slot[2] : g_tex_h;
    float ulo = 1e30f, uhi = -1e30f;
    for (uint32_t i = 0; i < n; i++) {
        float u = *(const float *)(v + i * stride + g_uv_off);
        if (u < ulo) ulo = u;
        if (u > uhi) uhi = u;
    }
    float tw = slot && slot[1] > 0 ? (float)slot[1] : g_tex_w;
    float pxpt = (hi - lo) / ((uhi - ulo) * tw);   // screen px per picture texel
    // the strips' inner part covering the picture's edge columns: the inset, + half a texel and half a pixel — the
    // picture's outermost screen column is filtered against the texel beyond its rectangle (the texture's padding: a
    // dark 1-px line at the right seam at 1080p)
    float ov = (float)widebg_inset(wb) * pxpt + 0.5f * pxpt + 0.5f;
    float need = g_ox + ov;                          // screen px each strip spans (margin + overlap)
    int all = 1;
    for (int side = 0; side < 2; side++) {
        float sw_t, u1, v1;
        void *tex = widebg_tex(wb, side, g_strip_dev, &sw_t, &u1, &v1);
        if (!tex || g_nstrip >= MAX_STRIPS) { all = 0; continue; }
        float sw = sw_t * pxpt;
        if (sw < need && need <= sw * 1.15f) sw = need;   // a screen a bit wider than the strips: stretch them (≤ 15%)
        float vis = sw < need ? sw : need;
        if (sw < need - 0.5f) all = 0;
        strip_draw_t *d = &g_strip[g_nstrip++];
        d->tex = tex; d->prim = g_strip_prim; d->n = n; d->stride = stride;
        d->nprim = g_strip_prim == PT_TRIANGLELIST ? n / 3 : n - 2;
        memcpy(d->v, v, (size_t)n * stride);
        for (uint32_t i = 0; i < n; i++) {
            uint8_t *o = d->v + (size_t)i * stride;
            int at_lo = *(const float *)(v + i * stride) == lo;
            float *x = (float *)o, *u = (float *)(o + g_uv_off), *vv = (float *)(o + g_uv_off + 4);
            if (side == 0) {   // left: its right edge on the picture's left edge (lo + g_ox), + the inset
                *x = at_lo ? lo + g_ox + ov - vis : lo + g_ox + ov;
                *u = at_lo ? u1 * (1.0f - vis / sw) : u1;
            } else {
                *x = at_lo ? hi + g_ox - ov : hi + g_ox - ov + vis;
                *u = at_lo ? 0.0f : u1 * (vis / sw);
            }
            *vv = (*vv * th - (float)rect[1]) / (float)rect[3] * v1;
        }
    }
    return all;
}

static char remap_group(uint8_t *v, uint32_t n, uint32_t stride) {
    float lo = 1e30f, hi = -1e30f, ylo = 1e30f, yhi = -1e30f;
    for (uint32_t i = 0; i < n; i++) {
        float x = *(float *)(v + i * stride), y = *(float *)(v + i * stride + 4);
        if (x < lo) lo = x;
        if (x > hi) hi = x;
        if (y < ylo) ylo = y;
        if (y > yhi) yhi = y;
    }
    float kx = 640.0f / g_vw, ky = 480.0f / g_h;
    // full width; retail's screen shake (0x438cc18) moves the scene RT / fades a few px, so allow ±6 virtual px
    float tol = 6.0f * g_vw / 640.0f;
    int full = lo <= tol && hi >= g_vw - tol && hi - lo >= g_vw - tol;
    char act = A_CENTRE;
    if (full) {
        // a fill (no texture / RT / tiny texture / a few texels of an atlas stretched across) → stretch; a picture
        // covering the whole screen → pillarbox (black margins) unless fullbg=stretch; a banner → centre + clip
        float ulo = 0, uhi = 0;
        if (g_tex_kind == 3 && g_uv_off >= 0 && (uint32_t)g_uv_off + 8 <= stride) {
            ulo = 1e30f; uhi = -1e30f;
            for (uint32_t i = 0; i < n; i++) {
                float u = *(float *)(v + i * stride + g_uv_off);
                if (u < ulo) ulo = u;
                if (u > uhi) uhi = u;
            }
        }
        int fill = g_tex_kind != 3 || (uhi - ulo) * g_tex_w < 32.0f;
        int screen = ylo <= 0.5f && yhi >= g_h - 0.5f;
        // the table's per-picture choice applies in auto and cover (cover's exceptions: a C rule keeps the picture)
        // … and over a widened picture in any mode (g_widened: its frames / vignettes must reach the screen's edges too)
        const rule_t *r = (!fill && g_nrule && (g_fullbg == BG_AUTO || g_fullbg == BG_COVER || g_widened))
                        ? match(lo * kx, ylo * ky, hi * kx, yhi * ky) : NULL;
        // a picture with side strips is widened in every fullbg mode (1.26: its own switch, mod.screen.widen_on); the
        // mode says what happens to the pictures that have none
        const widebg_t *wb = !fill && screen && g_tex_path && g_strip_prim && widebg_on() ? widebg_find(g_tex_path) : NULL;
        if (fill) act = A_STRETCH;
        else if (wb) {   // outpainted side strips: the picture centred, the strips beside it
            if (!widen_strips(wb, v, n, stride, lo, hi)) g_need_clear = 1;
            g_widened = 1;
            for (uint32_t i = 0; i < n; i++) *(float *)(v + i * stride) += g_ox;
            g_margins_used = 1;
            g_census[1]++;
            int k = g_ninv[g_cur];
            if (k < MAX_INV) {
                wide_draw_t *d = &g_inv[g_cur][k];
                d->tex = g_tex; d->path = g_tex_path; d->kind = g_tex_kind; d->act = A_WIDEN;
                d->x0 = lo * kx; d->x1 = hi * kx; d->y0 = ylo * ky; d->y1 = yhi * ky;
                g_ninv[g_cur] = k + 1;
            }
            return A_WIDEN;
        }
        else if (g_fullbg == BG_STRETCH) act = A_STRETCH;
        else if (r && (r->side == A_STRETCH || r->side == A_COVER || r->side == A_EXTEND)) act = r->side;
        else if (g_fullbg == BG_COVER && screen && !(r && r->side == A_CENTRE)) act = A_COVER;
        else if (screen && !g_margins_used) g_need_clear = 1;
    }
    if (act == A_EXTEND) {   // positions stay retail's (+ centre offset); wide_remap splits the quad in three
        g_extend = 1;
        g_margins_used = 1;
        int k = g_ninv[g_cur];
        if (k < MAX_INV) {
            wide_draw_t *d = &g_inv[g_cur][k];
            d->tex = g_tex; d->path = g_tex_path; d->kind = g_tex_kind; d->act = act;
            d->x0 = lo * kx; d->x1 = hi * kx; d->y0 = ylo * ky; d->y1 = yhi * ky;
            g_ninv[g_cur] = k + 1;
        }
        return act;
    }
    if (act == A_COVER) {   // scale to the full width, crop rows evenly (v about its centre): no distortion
        if (g_uv_off >= 0 && (uint32_t)g_uv_off + 8 <= stride) {
            float vlo = 1e30f, vhi = -1e30f;
            for (uint32_t i = 0; i < n; i++) {
                float vv = *(float *)(v + i * stride + g_uv_off + 4);
                if (vv < vlo) vlo = vv;
                if (vv > vhi) vhi = vv;
            }
            float vc = (vlo + vhi) * 0.5f, vh = (vhi - vlo) * 0.5f / g_sx;
            for (uint32_t i = 0; i < n; i++) {
                float *vv = (float *)(v + i * stride + g_uv_off + 4);
                *vv = vc + (*vv < vc ? -vh : vh);
            }
        }
        act = A_STRETCH;
        g_covered = 1;
        g_covered_path = g_tex_path;
    }
    if (g_force && !full && act == A_CENTRE) act = g_force;   // a mod's own draws (mod.screen.anchor)
    else if (act == A_CENTRE && !full && g_nrule) {
        const rule_t *r = match(lo * kx, ylo * ky, hi * kx, yhi * ky);
        if (r) act = r->side;
        if (act == A_ONCOVER && (!g_covered || (r->on[0] && !glob(r->on, g_covered_path)))) act = A_CENTRE;
    }
    if (act == A_ONCOVER && !g_covered) act = A_CENTRE;   // the picture under it is not zoomed: plain centre
    if (act == A_ONCOVER) {   // follow the zoomed picture: centre mapped like its pixels (x × sx, y × sx about the
                              // middle), size kept, clamped onto the screen
        float cx = (lo + hi) * 0.5f, cy = (ylo + yhi) * 0.5f, hw = (hi - lo) * 0.5f, hh = (yhi - ylo) * 0.5f;
        float W = (float)g_gfx.game_w, m = 2.0f * g_h / 480.0f;
        float nx = cx * g_sx, ny = (cy - g_h * 0.5f) * g_sx + g_h * 0.5f;
        if (nx > W - hw - m) nx = W - hw - m;
        if (nx < hw + m) nx = hw + m;
        if (ny > g_h - hh - m) ny = g_h - hh - m;
        if (ny < hh + m) ny = hh + m;
        for (uint32_t i = 0; i < n; i++) {
            *(float *)(v + i * stride) += nx - cx;
            *(float *)(v + i * stride + 4) += ny - cy;
        }
        g_margins_used = 1;
        g_census[1]++;
        int k = g_ninv[g_cur];
        if (k < MAX_INV) {
            wide_draw_t *d = &g_inv[g_cur][k];
            d->tex = g_tex; d->path = g_tex_path; d->kind = g_tex_kind; d->act = act;
            d->x0 = lo * kx; d->x1 = hi * kx; d->y0 = ylo * ky; d->y1 = yhi * ky;
            g_ninv[g_cur] = k + 1;
        }
        return act;
    }
    float dx = act == A_LEFT ? g_ox * (1.0f - g_hud) : act == A_RIGHT ? g_ox * (1.0f + g_hud) : g_ox;
    if (act == A_PROP || act == A_NEAR) {
        // P (event standees): the shift grows with the picture's centre — −1 at the left rest position (centre 154:
        // Tear's −102..410), +1 at the right one (496: 240..752), 0 in the middle — so a standee walking across the
        // screen moves continuously instead of jumping at a boundary.  N (emote marks: sweat, "?", …): the shift of
        // the nearest standee (this frame's, else the previous frame's), so the mark stays where retail put it
        // relative to the face.
        float cx = (lo + hi) * 0.5f * kx;
        if (act == A_NEAR) {
            int f = g_nprop[g_cur] ? g_cur : g_cur ^ 1;
            float best = 1e30f, bc = cx;
            for (int i = 0; i < g_nprop[f]; i++) {
                float d = fabsf(g_prop[f][i] - cx);
                if (d < best) { best = d; bc = g_prop[f][i]; }
            }
            cx = bc;
        } else if (g_nprop[g_cur] < MAX_PROP) g_prop[g_cur][g_nprop[g_cur]++] = cx;
        float t = (cx - 320.0f) / 166.0f;
        t = t < -1.0f ? -1.0f : t > 1.0f ? 1.0f : t;
        dx = g_ox * (1.0f + g_hud * t);
    }
    int vis = 1;
    if (act == A_CENTRE && g_clip) vis = clip_group(v, n, stride, lo, hi) != 2;
    g_census[act == A_STRETCH ? 4 : act == A_CENTRE ? 5 : 1]++;
    if (act != A_CENTRE) g_margins_used = 1;
    for (uint32_t i = 0; i < n; i++) {
        float *x = (float *)(v + i * stride);
        *x = act == A_STRETCH ? *x * g_sx : *x + dx;
    }
    int k = g_ninv[g_cur];
    if (vis && k < MAX_INV) {
        wide_draw_t *d = &g_inv[g_cur][k];
        d->tex = g_tex; d->path = g_tex_path; d->kind = g_tex_kind; d->act = act;
        d->x0 = lo * kx; d->x1 = hi * kx; d->y0 = ylo * ky; d->y1 = yhi * ky;
        g_ninv[g_cur] = k + 1;
    }
    return act;
}

// A_EXTEND: a full-width picture quad (6 vertices, triangle list) → three quads: its left half at native scale on
// the left edge, its right half on the right edge, the source's centre column stretched over the gap (frames /
// borders whose middle is uniform along x).  Each piece is the original six vertices with x / u re-targeted, so
// the winding and the other fields stay retail's.
static void extend_quad(const uint8_t *src, uint8_t *dst, uint32_t stride) {
    float lo = 1e30f, hi = -1e30f, ulo = 0, uhi = 0;
    for (int i = 0; i < 6; i++) {
        float x = *(const float *)(src + i * stride);
        if (x < lo) lo = x;
        if (x > hi) hi = x;
    }
    for (int i = 0; i < 6; i++) {
        float x = *(const float *)(src + i * stride), u = *(const float *)(src + i * stride + g_uv_off);
        if (x == lo) ulo = u; else uhi = u;
    }
    float W = (float)g_gfx.game_w, half = (hi - lo) * 0.5f, um = (ulo + uhi) * 0.5f;
    const float px[3][2] = { { 0, half }, { half, W - half }, { W - half, W } }, pu[3][2] = { { ulo, um }, { um, um }, { um, uhi } };
    for (int p = 0; p < 3; p++)
        for (int i = 0; i < 6; i++) {
            uint8_t *o = dst + (size_t)(p * 6 + i) * stride;
            memcpy(o, src + i * stride, stride);
            int at_lo = *(const float *)(src + i * stride) == lo;
            *(float *)o = px[p][at_lo ? 0 : 1];
            *(float *)(o + g_uv_off) = pu[p][at_lo ? 0 : 1];
        }
}
static uint8_t *g_buf2; static size_t g_cap2;
static uint32_t g_out_prims;
uint32_t wide_out_prims(void) { uint32_t n = g_out_prims; g_out_prims = 0; return n; }

const void *wide_remap(int prim, uint32_t nprim, const void *verts, uint32_t n, uint32_t stride) {
    (void)nprim;
    if (!g_on || !g_fvf_rhw || !verts || !n || stride < 8) return NULL;
    if (!g_target_game) { g_census[6]++; return NULL; }
    size_t bytes = (size_t)n * stride;
    if (bytes > g_cap) {
        uint8_t *b = (uint8_t *)realloc(g_buf, bytes);
        if (!b) return NULL;
        g_buf = b; g_cap = bytes;
    }
    memcpy(g_buf, verts, bytes);
    g_census[0]++;
    uint32_t grp = n;
    if (prim == PT_TRIANGLELIST) grp = (n % 6 == 0) ? 6 : 3;
    else if (prim == PT_LINELIST) grp = 2;
    else if (prim == PT_POINTLIST) grp = 1;
    g_extend = 0;
    g_strip_prim = prim;   // 0 = an indexed call: no strips
    char acts[512]; uint32_t ng = 0;
    for (uint32_t i = 0; i + grp <= n; i += grp, ng++) {
        char a = remap_group(g_buf + (size_t)i * stride, grp, stride);
        if (ng < sizeof acts) acts[ng] = a;
    }
    if (!g_extend) return g_buf;
    // rebuild with the extended quads (triangle lists of whole quads only; otherwise draw as remapped)
    if (prim != PT_TRIANGLELIST || grp != 6 || g_uv_off < 0 || (uint32_t)g_uv_off + 8 > stride || ng > sizeof acts) {
        for (uint32_t g = 0; g < ng && g < sizeof acts; g++)   // fall back: centre what was meant to extend
            if (acts[g] == A_EXTEND) for (uint32_t i = 0; i < grp; i++) *(float *)(g_buf + ((size_t)g * grp + i) * stride) += g_ox;
        return g_buf;
    }
    uint32_t out = 0;
    for (uint32_t g = 0; g < ng; g++) out += acts[g] == A_EXTEND ? 18 : 6;
    if ((size_t)out * stride > g_cap2) {
        uint8_t *b = (uint8_t *)realloc(g_buf2, (size_t)out * stride);
        if (!b) return g_buf;
        g_buf2 = b; g_cap2 = (size_t)out * stride;
    }
    uint8_t *o = g_buf2;
    for (uint32_t g = 0; g < ng; g++) {
        const uint8_t *q = g_buf + (size_t)g * 6 * stride;
        if (acts[g] == A_EXTEND) { extend_quad(q, o, stride); o += 18 * stride; }
        else { memcpy(o, q, 6 * stride); o += 6 * stride; }
    }
    g_out_prims = out / 3;
    return g_buf2;
}

void wide_count_vb(int indexed) { if (g_on && g_fvf_rhw) g_census[indexed ? 3 : 2]++; }

void wide_frame(void) {
    if (!g_on) return;
    g_cur ^= 1;
    g_ninv[g_cur] = 0;
    g_nprop[g_cur] = 0;
    g_margins_used = 0; g_widened = 0;
    g_covered = 0;
    g_covered_path = NULL;
    memset(g_ghit[g_cur], 0, sizeof g_ghit[g_cur]);
    if (++g_frames % 600 == 0) {
        ml_log("[wide] census /600 presents: RHW draws %u: stretched %u centred %u anchored %u; off-target %u, "
               "markers %u, VB-RHW %u/%u", g_census[0], g_census[4], g_census[5], g_census[1], g_census[6],
               g_census[7], g_census[2], g_census[3]);
        memset(g_census, 0, sizeof g_census);
        for (int i = 0; i < 16; i++)
            if (g_hist_n[i][0] + g_hist_n[i][1] + g_hist_n[i][2] + g_hist_n[i][3])
                ml_log("[wide]   vs 0x%08x: DP %u DIP %u DPUP %u DIPUP %u", g_hist_fvf[i], g_hist_n[i][0], g_hist_n[i][1],
                       g_hist_n[i][2], g_hist_n[i][3]);
        memset(g_hist_n, 0, sizeof g_hist_n);
    }
}

void wide_reload_rules(void) { load_rules(); g_rules_loaded = 1; }

void wide_force(char side) { g_force = (side == A_LEFT || side == A_RIGHT || side == A_CENTRE) ? side : 0; }
