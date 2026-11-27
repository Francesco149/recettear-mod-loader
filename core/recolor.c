// core/recolor.c — region recolour.  See recolor.h.
#include "recolor.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>

#define MAX_SEEDS 48
#define MAX_IMAGES 64
#define MAX_ISEEDS 96
#define MAX_RECTS 256

typedef struct { float L, a, b, tol; } seed_t;
typedef struct { char id[32], name[64]; float lw; int hidden, nseed; seed_t seed[MAX_SEEDS]; } region_t;
typedef struct { int region, kind, x0, y0, x1, y1; } rect_t;          // kind 0 only, 1 not, 2 none
typedef struct {
    char glob[128];
    unsigned drop;                                                     // regions whose global seeds don't apply
    int nseed; struct { int region; seed_t s; } seed[MAX_ISEEDS];
    int nrect; rect_t rect[MAX_RECTS];
} image_t;
struct rr_rules { int nreg, nimg; region_t reg[RR_MAX_REGIONS]; image_t *img[MAX_IMAGES]; };

// ---- colour -------------------------------------------------------------------------------------------------
static float g_lin[256];
static int g_lin_ok;
static void lin_init(void) {
    if (g_lin_ok) return;
    for (int i = 0; i < 256; i++) {
        float c = i / 255.0f;
        g_lin[i] = c <= 0.04045f ? c / 12.92f : powf((c + 0.055f) / 1.055f, 2.4f);
    }
    g_lin_ok = 1;
}
static float lab_f(float t) { return t > 0.008856f ? cbrtf(t) : 7.787f * t + 16.0f / 116.0f; }
static float lab_finv(float t) { float t3 = t * t * t; return t3 > 0.008856f ? t3 : (t - 16.0f / 116.0f) / 7.787f; }
static int to8(float c) {
    c = c <= 0.0031308f ? 12.92f * c : 1.055f * powf(c > 0 ? c : 0, 1 / 2.4f) - 0.055f;
    int v = (int)lroundf(c * 255.0f);
    return v < 0 ? 0 : v > 255 ? 255 : v;
}
void rr_rgb_to_lab(int R, int G, int B, float *L, float *a, float *b) {
    lin_init();
    float r = g_lin[R & 255], g = g_lin[G & 255], bl = g_lin[B & 255];
    float x = (0.4124f * r + 0.3576f * g + 0.1805f * bl) / 0.95047f;
    float y =  0.2126f * r + 0.7152f * g + 0.0722f * bl;
    float z = (0.0193f * r + 0.1192f * g + 0.9505f * bl) / 1.08883f;
    float fx = lab_f(x), fy = lab_f(y), fz = lab_f(z);
    *L = 116 * fy - 16; *a = 500 * (fx - fy); *b = 200 * (fy - fz);
}
void rr_lab_to_rgb(float L, float a, float b, int *R, int *G, int *B) {
    float fy = (L + 16) / 116, fx = fy + a / 500, fz = fy - b / 200;
    float x = lab_finv(fx) * 0.95047f, y = lab_finv(fy), z = lab_finv(fz) * 1.08883f;
    *R = to8( 3.2406f * x - 1.5372f * y - 0.4986f * z);
    *G = to8(-0.9689f * x + 1.8758f * y + 0.0415f * z);
    *B = to8( 0.0557f * x - 0.2040f * y + 1.0570f * z);
}

// per-call memo: pictures reuse few colours (the field sheet: ~90), the LAB maths is the cost
#define MEMO_BITS 16
typedef struct { uint64_t key; float v[3]; } memo_t;   // key 0 = empty (keys carry bit 63)
static float *memo_get(memo_t *m, uint64_t key) {
    if (!m) return NULL;
    key |= 1ull << 63;
    unsigned i = (unsigned)((key * 0x9E3779B97F4A7C15ull) >> (64 - MEMO_BITS));
    for (int n = 0; n < 8; n++, i = (i + 1) & ((1u << MEMO_BITS) - 1)) {
        if (m[i].key == key) return m[i].v;
        if (!m[i].key) { m[i].key = key; m[i].v[0] = NAN; return m[i].v; }
    }
    return NULL;
}
static void lab_memo(memo_t *m, const uint8_t *p, float *L, float *A, float *B) {
    float *c = memo_get(m, (uint64_t)p[0] << 16 | p[1] << 8 | p[2]);
    if (c && !isnan(c[0])) { *L = c[0]; *A = c[1]; *B = c[2]; return; }
    rr_rgb_to_lab(p[0], p[1], p[2], L, A, B);
    if (c) { c[0] = *L; c[1] = *A; c[2] = *B; }
}

// ---- rules --------------------------------------------------------------------------------------------------
static int find_region(const rr_rules *r, const char *id) {
    for (int i = 0; i < r->nreg; i++) if (!strcmp(r->reg[i].id, id)) return i;
    return -1;
}
void rr_free(rr_rules *r) {
    if (!r) return;
    for (int i = 0; i < r->nimg; i++) free(r->img[i]);
    free(r);
}
#define FAIL(...) do { snprintf(err, errlen, __VA_ARGS__); rr_free(r); return NULL; } while (0)

rr_rules *rr_parse(const char *text, char *err, int errlen) {
    char dummy[8];
    if (!err) { err = dummy; errlen = sizeof dummy; }
    err[0] = 0;
    rr_rules *r = calloc(1, sizeof *r);
    if (!r) { snprintf(err, errlen, "out of memory"); return NULL; }
    image_t *cur = NULL;
    int lineno = 0;
    const char *p = text;
    while (p && *p) {
        const char *e = strchr(p, '\n');
        size_t n = e ? (size_t)(e - p) : strlen(p);
        char line[512];
        if (n >= sizeof line) n = sizeof line - 1;
        memcpy(line, p, n); line[n] = 0;
        p = e ? e + 1 : NULL;
        lineno++;
        char *h = strchr(line, '#'); if (h) *h = 0;
        char kw[16] = "", a1[128] = "";
        int off = 0;
        if (sscanf(line, " %15s%n", kw, &off) != 1) continue;
        const char *rest = line + off;
        float v[5]; int iv[4];
        if (!strcmp(kw, "region")) {
            int o2 = 0;
            if (sscanf(rest, " %31s%n", a1, &o2) != 1) FAIL("line %d: region ID name", lineno);
            if (r->nreg >= RR_MAX_REGIONS) FAIL("line %d: too many regions", lineno);
            if (find_region(r, a1) >= 0) FAIL("line %d: region %s twice", lineno, a1);
            region_t *g = &r->reg[r->nreg++];
            snprintf(g->id, sizeof g->id, "%s", a1);
            const char *nm = rest + o2;
            while (*nm == ' ' || *nm == '\t') nm++;
            snprintf(g->name, sizeof g->name, "%s", *nm ? nm : a1);
            size_t k = strlen(g->name);
            while (k && isspace((unsigned char)g->name[k - 1])) g->name[--k] = 0;
            g->lw = 0.5f;
            g->hidden = !strncmp(a1, "keep", 4);
        } else if (!strcmp(kw, "seed")) {
            if (sscanf(rest, " %127s %f %f %f %f", a1, &v[0], &v[1], &v[2], &v[3]) != 5 || v[3] <= 0)
                FAIL("line %d: seed ID L a b tol", lineno);
            int ri = find_region(r, a1);
            if (ri < 0) FAIL("line %d: unknown region %s", lineno, a1);
            seed_t s = { v[0], v[1], v[2], v[3] };
            if (cur) {
                if (cur->nseed >= MAX_ISEEDS) FAIL("line %d: too many image seeds", lineno);
                cur->seed[cur->nseed].region = ri; cur->seed[cur->nseed++].s = s;
            } else {
                region_t *g = &r->reg[ri];
                if (g->nseed >= MAX_SEEDS) FAIL("line %d: too many seeds", lineno);
                g->seed[g->nseed++] = s;
            }
        } else if (!strcmp(kw, "drop")) {
            if (!cur || sscanf(rest, " %127s", a1) != 1) FAIL("line %d: drop ID (inside an image block)", lineno);
            int ri = find_region(r, a1);
            if (ri < 0) FAIL("line %d: unknown region %s", lineno, a1);
            cur->drop |= 1u << ri;
        } else if (!strcmp(kw, "lw")) {
            if (sscanf(rest, " %127s %f", a1, &v[0]) != 2) FAIL("line %d: lw ID w", lineno);
            int ri = find_region(r, a1);
            if (ri < 0) FAIL("line %d: unknown region %s", lineno, a1);
            r->reg[ri].lw = v[0];
        } else if (!strcmp(kw, "image")) {
            if (sscanf(rest, " %127s", a1) != 1) FAIL("line %d: image GLOB", lineno);
            if (r->nimg >= MAX_IMAGES) FAIL("line %d: too many images", lineno);
            cur = calloc(1, sizeof *cur);
            if (!cur) FAIL("out of memory");
            r->img[r->nimg++] = cur;
            for (char *c = a1; *c; c++) *c = *c == '\\' ? '/' : (char)tolower((unsigned char)*c);
            snprintf(cur->glob, sizeof cur->glob, "%s", a1);
        } else if (!strcmp(kw, "only") || !strcmp(kw, "not") || !strcmp(kw, "none")) {
            if (!cur) FAIL("line %d: %s outside an image block", lineno, kw);
            if (cur->nrect >= MAX_RECTS) FAIL("line %d: too many rects", lineno);
            rect_t *q = &cur->rect[cur->nrect];
            if (!strcmp(kw, "none")) {
                if (sscanf(rest, " %d %d %d %d", &iv[0], &iv[1], &iv[2], &iv[3]) != 4) FAIL("line %d: none x0 y0 x1 y1", lineno);
                q->region = -1; q->kind = 2;
            } else {
                if (sscanf(rest, " %127s %d %d %d %d", a1, &iv[0], &iv[1], &iv[2], &iv[3]) != 5)
                    FAIL("line %d: %s ID x0 y0 x1 y1", lineno, kw);
                q->region = find_region(r, a1);
                if (q->region < 0) FAIL("line %d: unknown region %s", lineno, a1);
                q->kind = kw[0] == 'o' ? 0 : 1;
            }
            q->x0 = iv[0]; q->y0 = iv[1]; q->x1 = iv[2]; q->y1 = iv[3];
            cur->nrect++;
        } else FAIL("line %d: unknown directive %s", lineno, kw);
    }
    if (!r->nreg) FAIL("no regions");
    return r;
}

int rr_regions(const rr_rules *r) { return r ? r->nreg : 0; }
const char *rr_region_id(const rr_rules *r, int i) { return r && i >= 0 && i < r->nreg ? r->reg[i].id : NULL; }
const char *rr_region_name(const rr_rules *r, int i) { return r && i >= 0 && i < r->nreg ? r->reg[i].name : NULL; }
int rr_region_hidden(const rr_rules *r, int i) { return r && i >= 0 && i < r->nreg ? r->reg[i].hidden : 0; }
int rr_images(const rr_rules *r) { return r ? r->nimg : 0; }
const char *rr_image_glob(const rr_rules *r, int i) { return r && i >= 0 && i < r->nimg ? r->img[i]->glob : NULL; }

static int glob_match(const char *g, const char *s) {
    for (; *g; g++, s++) {
        if (*g == '*') {
            for (g++; ; s++) { if (glob_match(g, s)) return 1; if (!*s) return 0; }
        }
        if (!*s || (*g != '?' && *g != *s)) return 0;
    }
    return !*s;
}
int rr_match(const rr_rules *r, const char *path) {
    if (!r || !path) return -1;
    for (int i = 0; i < r->nimg; i++) if (glob_match(r->img[i]->glob, path)) return i;
    return -1;
}

// ---- segment ------------------------------------------------------------------------------------------------
int rr_segment(const rr_rules *r, int image, const uint8_t *rgba, int w, int h, uint8_t *seg, uint8_t *wt) {
    if (!r || image < 0 || image >= r->nimg) return 0;
    const image_t *im = r->img[image];
    // per region: its seeds for this image, its rect rules
    const seed_t *sp[RR_MAX_REGIONS][MAX_SEEDS + MAX_ISEEDS];
    int ns[RR_MAX_REGIONS], has_only[RR_MAX_REGIONS];
    for (int g = 0; g < r->nreg; g++) {
        ns[g] = 0; has_only[g] = 0;
        for (int k = 0; k < im->nseed; k++) if (im->seed[k].region == g) sp[g][ns[g]++] = &im->seed[k].s;
        if (!(im->drop & (1u << g))) for (int k = 0; k < r->reg[g].nseed; k++) sp[g][ns[g]++] = &r->reg[g].seed[k];
        for (int k = 0; k < im->nrect; k++) if (im->rect[k].kind == 0 && im->rect[k].region == g) has_only[g] = 1;
    }
    int count = 0;
    memo_t *memo = calloc(1u << MEMO_BITS, sizeof *memo);
    memo_t *cls = calloc(1u << MEMO_BITS, sizeof *cls);   // (colour, allowed set) → region, weight
    for (int y = 0; y < h; y++) {
        // rects that touch this row
        const rect_t *rows[MAX_RECTS]; int nr = 0;
        for (int k = 0; k < im->nrect; k++) if (y >= im->rect[k].y0 && y < im->rect[k].y1) rows[nr++] = &im->rect[k];
        for (int x = 0; x < w; x++) {
            size_t i = (size_t)y * w + x;
            const uint8_t *p = rgba + i * 4;
            seg[i] = RR_NONE; wt[i] = 0;
            if (p[3] == 0 || (p[0] == 0 && p[1] == 255 && p[2] == 0)) continue;
            unsigned allow = (1u << r->nreg) - 1, inside_only = 0;
            int blocked = 0;
            for (int k = 0; k < nr; k++) {
                const rect_t *q = rows[k];
                if (x < q->x0 || x >= q->x1) continue;
                if (q->kind == 2) { blocked = 1; break; }
                if (q->kind == 1) allow &= ~(1u << q->region);
                else inside_only |= 1u << q->region;
            }
            if (blocked) continue;
            for (int g = 0; g < r->nreg; g++) if (has_only[g] && !(inside_only & (1u << g))) allow &= ~(1u << g);
            if (!allow) continue;
            float *cc = memo_get(cls, ((uint64_t)allow << 24) ^ ((uint64_t)p[0] << 16 | p[1] << 8 | p[2]));
            if (cc && !isnan(cc[0])) {
                if (cc[0] >= 0) {
                    seg[i] = (uint8_t)cc[0]; wt[i] = (uint8_t)cc[1];
                    if (!r->reg[seg[i]].hidden) count++;
                }
                continue;
            }
            float L, A, B;
            lab_memo(memo, p, &L, &A, &B);
            float best = 1.0f; int bg = -1;
            for (int g = 0; g < r->nreg; g++) {
                if (!(allow & (1u << g))) continue;
                float lw = r->reg[g].lw;
                for (int k = 0; k < ns[g]; k++) {
                    const seed_t *s = sp[g][k];
                    float dL = (L - s->L) * lw, da = A - s->a, db = B - s->b;
                    float d = sqrtf(dL * dL + da * da + db * db) / s->tol;
                    if (d < best) { best = d; bg = g; }
                }
            }
            if (bg < 0) { if (cc) cc[0] = -1; continue; }
            float t = best <= 0.6f ? 0.0f : (best - 0.6f) / 0.4f;
            float wv = 1.0f - t * t * (3 - 2 * t);
            seg[i] = (uint8_t)bg; wt[i] = (uint8_t)lroundf(wv * 255.0f);
            if (cc) { cc[0] = bg; cc[1] = wt[i]; }
            if (!r->reg[bg].hidden) count++;
        }
    }
    free(memo); free(cls);
    return count;
}

// ---- apply --------------------------------------------------------------------------------------------------
int rr_apply(const rr_rules *r, const uint8_t *seg, const uint8_t *wt, uint8_t *rgba, int w, int h,
             const rr_target *t) {
    if (!r) return 0;
    int any = 0;
    for (int g = 0; g < r->nreg; g++) if (t[g].on && !r->reg[g].hidden) any = 1;
    if (!any) return 0;
    size_t np = (size_t)w * h;
    memo_t *memo = calloc(1u << MEMO_BITS, sizeof *memo);
    memo_t *out = calloc(1u << MEMO_BITS, sizeof *out);   // (colour, region, weight) → new colour
    double sum[RR_MAX_REGIONS][4] = { { 0 } };
    for (size_t i = 0; i < np; i++) {
        if (seg[i] == RR_NONE || wt[i] < 128 || !t[seg[i]].on) continue;
        float L, A, B;
        lab_memo(memo, rgba + i * 4, &L, &A, &B);
        double k = wt[i] / 255.0;
        sum[seg[i]][0] += L * k; sum[seg[i]][1] += A * k; sum[seg[i]][2] += B * k; sum[seg[i]][3] += k;
    }
    struct { float mL, ma, mb, rot_c, rot_s, scale; int rot; } m[RR_MAX_REGIONS];
    for (int g = 0; g < r->nreg; g++) {
        double k = sum[g][3] > 0 ? sum[g][3] : 1;
        m[g].mL = (float)(sum[g][0] / k); m[g].ma = (float)(sum[g][1] / k); m[g].mb = (float)(sum[g][2] / k);
        if (m[g].mL < 1) m[g].mL = 1;
        if (m[g].mL > 99) m[g].mL = 99;
        float mc = hypotf(m[g].ma, m[g].mb), tc = hypotf(t[g].a, t[g].b);
        m[g].rot = mc > 4.0f;
        if (m[g].rot) {
            float ang = atan2f(t[g].b, t[g].a) - atan2f(m[g].mb, m[g].ma);
            m[g].rot_c = cosf(ang); m[g].rot_s = sinf(ang); m[g].scale = tc / mc;
        }
    }
    int changed = 0;
    for (size_t i = 0; i < np; i++) {
        int g = seg[i];
        if (g == RR_NONE || !wt[i] || !t[g].on || r->reg[g].hidden) continue;
        uint8_t *p = rgba + i * 4;
        float *oc = memo_get(out, (uint64_t)p[0] << 16 | p[1] << 8 | p[2] | (uint64_t)g << 24 | (uint64_t)wt[i] << 32);
        if (oc && !isnan(oc[0])) {
            if (p[0] != (uint8_t)oc[0] || p[1] != (uint8_t)oc[1] || p[2] != (uint8_t)oc[2]) changed++;
            p[0] = (uint8_t)oc[0]; p[1] = (uint8_t)oc[1]; p[2] = (uint8_t)oc[2];
            continue;
        }
        float L, A, B;
        lab_memo(memo, p, &L, &A, &B);
        float mL = m[g].mL, tL = t[g].L, nL;
        nL = L <= mL ? L * (tL / mL) : tL + (L - mL) * ((100 - tL) / (100 - mL));
        float na, nb;
        if (m[g].rot) {
            na = (A * m[g].rot_c - B * m[g].rot_s) * m[g].scale;
            nb = (A * m[g].rot_s + B * m[g].rot_c) * m[g].scale;
        } else { na = t[g].a + (A - m[g].ma); nb = t[g].b + (B - m[g].mb); }
        float k = wt[i] / 255.0f;
        nL = L + (nL - L) * k; na = A + (na - A) * k; nb = B + (nb - B) * k;
        int R, G, Bb;
        rr_lab_to_rgb(nL, na, nb, &R, &G, &Bb);
        if (R != p[0] || G != p[1] || Bb != p[2]) changed++;
        p[0] = (uint8_t)R; p[1] = (uint8_t)G; p[2] = (uint8_t)Bb;
        if (oc) { oc[0] = (float)R; oc[1] = (float)G; oc[2] = (float)Bb; }
    }
    free(memo); free(out);
    return changed ? changed : 1;   // a target set ⇒ the caller re-encodes even if no pixel moved
}
