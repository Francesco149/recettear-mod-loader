// rml_hd.c — the HD texture pack builder (S9): reads the user's own Recettear files, runs an AI upscaler over the 2D
// pictures, writes <out>/<game path>.png at N× their size + manifest.txt.  Nothing derived is shipped: this runs on the
// user's PC.  The loader's HD lookup then gives retail those pictures at N× texels with the logical size unchanged.
//
//   rml-hd probe --models DIR [--bin DIR] [--cpu]
//        the engine on this PC: a test picture through the model on the GPU (Vulkan), else on the CPU; prints
//        "gpu <name>\t<s/MP>" or "cpu <threads>\t<s/MP>" and exits 0, or "none" and exits 1
//   rml-hd build --game DIR --out DIR --models DIR [--bin DIR] [--scale 2] [--model realesr-animevideov3] [--cpu]
//        [--classic | --cpu-ai]   no usable GPU → the classic engine (Lanczos-3 + clamped sharpen, ~2 s/MP on one
//        core) unless --cpu-ai (the model on the CPU, ~1–3 min/MP); --classic forces it
//        [--include bmp/ [--include …]] [--exclude bmp/chr/ …] [--progress FILE] [--list]
//        [--pixel sharp|mmpx --pixel-include bmp/chr/ [--pixel-include …]]   pictures under a --pixel-include prefix
//        (and wanted by --include / --exclude) go through the pixel-art engine instead of the model: sharp = nearest
//        neighbour ×N, mmpx = MMPX ×2 (×4 = twice; ×3 = ×4 picked down nearest) — CPU, no ncnn, the exact palette kept
//        [--prune]   outputs of pictures this run does not want (left by an earlier run with other options) are
//        deleted with their manifest lines, so the loader stops using them
//        incremental: a picture whose source CRC is in the manifest with the same scale / engine is skipped (the
//        manifest's last line for a picture is the one that counts); --models is needed only when the model may run
//        [--widen DIR]   wide-background strips (DIR/index.txt as the wide-backgrounds mod's: `<game path> <left>
//        <right> [x y w h] [inset=k]`, native-scale strips): [left | the picture's columns k..w-k | right] is
//        upscaled as one image by the same engine, the HD strips are cut out of it → <out>/widebg/<strip file>.png
//        (the loader prefers them: the model treats both sides of the seam alike); kept by --prune
//
// Engine: ncnn (ncnn.dll / libncnn.so from --bin, C API, loaded at run time) running Real-ESRGAN's
// realesr-animevideov3 (BSD-3) in tiles; a GPU whose output fails the self-test (a lost device gives zeros) falls
// back to the CPU.
// Per picture: decode (BMP / TGA as retail does: BMP's pure green 0,255,0 = transparent, D3DX's colour key) → crop to
// the opaque box + 8 px → transparent pixels get their nearest opaque colours (no key colour bleeds in) → upscaler
// (the alpha channel is a second pass of the model) → pasted back at N× into the
// full texture; a picture that was fully opaque stays fully opaque.
//
// Archives: lnkdatas.bin + bin/data###.bin (LZSS) and the bmpdata.bin overlay (LZW, checked first), as retail
// (openrecet docs/formats/data-bin.md, bmpdata.md); a loose file in the game folder wins, as in retail.
// Build: tools/hd/Makefile (Linux for tests, x86_64 mingw for the shipped exe).
#define _CRT_SECURE_NO_WARNINGS
#include <ctype.h>
#include <errno.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#ifdef _WIN32
#include <windows.h>
#include <direct.h>
#include <process.h>
#define MKDIR(p) _mkdir(p)
#define SEP '\\'
#else
#include <sys/stat.h>
#include <sys/types.h>
#include <dirent.h>
#include <unistd.h>
#include <strings.h>
#include <sys/wait.h>
#define MKDIR(p) mkdir(p, 0755)
#define SEP '/'
#define _strnicmp strncasecmp
#endif

#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_PNG
#define STBI_ONLY_BMP
#define STBI_ONLY_TGA
#define STBI_ONLY_JPEG
#include "vendor/stb_image.h"
#define STB_IMAGE_WRITE_IMPLEMENTATION
#include "vendor/stb_image_write.h"
#include "vendor/bmp_lzw.h"

// ── small utilities ─────────────────────────────────────────────────────────────────────────────────────────────
static void die(const char *fmt, ...) {
    va_list ap; va_start(ap, fmt);
    fprintf(stderr, "rml-hd: "); vfprintf(stderr, fmt, ap); fprintf(stderr, "\n");
    va_end(ap);
    exit(2);
}
static char *xstrdup(const char *s) { char *d = malloc(strlen(s) + 1); if (!d) die("out of memory"); strcpy(d, s); return d; }
static void path_join(char *out, size_t n, const char *a, const char *b) {
    snprintf(out, n, "%s%c%s", a, SEP, b);
    for (char *p = out; *p; p++) if (*p == '/' || *p == '\\') *p = SEP;
}
static void mkdirs(const char *path) {   // every parent of path (path itself if it ends with a separator)
    char t[1024];
    snprintf(t, sizeof t, "%s", path);
    for (char *p = t + 1; *p; p++)
        if (*p == '/' || *p == '\\') { char c = *p; *p = 0; MKDIR(t); *p = c; }
}
static uint8_t *slurp(const char *path, size_t *n) {
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END);
    long sz = ftell(f);
    fseek(f, 0, SEEK_SET);
    uint8_t *b = sz > 0 ? malloc((size_t)sz) : NULL;
    if (b && fread(b, 1, (size_t)sz, f) != (size_t)sz) { free(b); b = NULL; }
    fclose(f);
    if (b) *n = (size_t)sz;
    return b;
}
static uint32_t crc32(const uint8_t *p, size_t n) {
    static uint32_t t[256];
    if (!t[1]) for (uint32_t i = 0; i < 256; i++) { uint32_t c = i; for (int k = 0; k < 8; k++) c = c & 1 ? 0xEDB88320u ^ (c >> 1) : c >> 1; t[i] = c; }
    uint32_t c = 0xFFFFFFFFu;
    while (n--) c = t[(c ^ *p++) & 0xFF] ^ (c >> 8);
    return c ^ 0xFFFFFFFFu;
}
static uint32_t be32(const uint8_t *p) { return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3]; }

// ── the game's archives ─────────────────────────────────────────────────────────────────────────────────────────
static const char *g_game;
static uint8_t *g_lnk, *g_bmpd;
static size_t g_nlnk, g_nbmpd;
static int32_t g_lnk_count, g_bmpd_count;
#define LNK_STRIDE 0x8c
#define BMPD_STRIDE 0x60
#define CHUNK 0xa00000u

static void archives_open(void) {
    char p[1024];
    path_join(p, sizeof p, g_game, "lnkdatas.bin");
    g_lnk = slurp(p, &g_nlnk);
    if (!g_lnk) {   // the Japanese release: a 5-byte header, bytes stored as 1 - b
        path_join(p, sizeof p, g_game, "lnkdata.bin");
        uint8_t *jp = slurp(p, &g_nlnk);
        if (!jp || g_nlnk < 9) die("no lnkdatas.bin / lnkdata.bin in %s", g_game);
        g_nlnk -= 5;
        g_lnk = malloc(g_nlnk);
        for (size_t i = 0; i < g_nlnk; i++) g_lnk[i] = (uint8_t)(1 - jp[i + 5]);
        free(jp);
    }
    g_lnk_count = (int32_t)be32(g_lnk);
    if (g_lnk_count < 0 || 4 + (size_t)g_lnk_count * LNK_STRIDE > g_nlnk) die("lnkdatas.bin: bad index");
    path_join(p, sizeof p, g_game, "bmpdata.bin");
    g_bmpd = slurp(p, &g_nbmpd);
    if (g_bmpd) {
        g_bmpd_count = (int32_t)be32(g_bmpd);
        if (g_bmpd_count < 0 || 4 + (size_t)g_bmpd_count * BMPD_STRIDE > g_nbmpd) { free(g_bmpd); g_bmpd = NULL; }
    }
}
static size_t lzss(const uint8_t *in, size_t nin, uint8_t *out, size_t nout) {
    size_t ip = 0, op = 0;
    for (;;) {
        if (ip >= nin) return op;
        uint8_t ctrl = in[ip++];
        for (int bit = 7; bit >= 0; --bit) {
            if (!(ctrl & (1 << bit))) {
                if (ip >= nin || op >= nout) return op;
                out[op++] = in[ip++];
            } else {
                if (ip + 2 > nin) return op;
                uint8_t b1 = in[ip++], b2 = in[ip++];
                unsigned back = ((b1 & 0xF0u) << 4) | b2;
                if (!back) return op;
                size_t len = b1 & 0x0Fu;
                if (!len) { if (ip >= nin) return op; len = (size_t)in[ip++] + 16; }
                if (back > op) return op;
                size_t src = op - back;
                for (size_t i = 0; i <= len && op < nout; ++i) out[op++] = out[src + i];
            }
        }
    }
}
static int data_read(size_t off, size_t len, uint8_t *dst) {
    while (len) {
        char name[32], p[1024];
        snprintf(name, sizeof name, "bin/data%03u.bin", (unsigned)(off / CHUNK));
        path_join(p, sizeof p, g_game, name);
        FILE *f = fopen(p, "rb");
        if (!f) return 0;
        size_t fo = off % CHUNK, take = CHUNK - fo < len ? CHUNK - fo : len;
        int ok = fseek(f, (long)fo, SEEK_SET) == 0 && fread(dst, 1, take, f) == take;
        fclose(f);
        if (!ok) return 0;
        dst += take; off += take; len -= take;
    }
    return 1;
}
// a game file's bytes: loose file, then bmpdata.bin, then lnkdatas.bin (retail's order)
static uint8_t *game_read(const char *name, size_t *n) {
    char p[1024];
    path_join(p, sizeof p, g_game, name);
    uint8_t *b = slurp(p, n);
    if (b) return b;
    for (int32_t i = 0; g_bmpd && i < g_bmpd_count; i++) {
        const uint8_t *e = g_bmpd + 4 + (size_t)i * BMPD_STRIDE;
        if (_strnicmp((const char *)e, name, 0x54)) continue;
        size_t ds = be32(e + 0x54), off = be32(e + 0x58), cs = be32(e + 0x5c);
        size_t start = 4 + (size_t)g_bmpd_count * BMPD_STRIDE + off;
        if (start + cs > g_nbmpd || !ds) return NULL;
        b = malloc(ds + 64);
        bmp_lzw_decompress(g_bmpd + start, cs, b);
        *n = ds;
        return b;
    }
    for (int32_t i = 0; i < g_lnk_count; i++) {
        const uint8_t *e = g_lnk + 4 + (size_t)i * LNK_STRIDE;
        if (strncmp((const char *)e, name, 0x80)) continue;
        size_t ds = be32(e + 0x80), off = be32(e + 0x84), cs = be32(e + 0x88);
        if (!cs || !ds) return NULL;
        uint8_t *c = malloc(cs);
        b = malloc(ds + 64);
        if (!c || !b || !data_read(off, cs, c)) { free(c); free(b); return NULL; }
        *n = lzss(c, cs, b, ds);
        free(c);
        return b;
    }
    return NULL;
}

// every picture name in the archives (bmpdata.bin + lnkdatas.bin, de-duplicated, lower case '/')
typedef struct { char name[132]; } name_t;
static name_t *g_names;
static int g_nnames;
static int is_picture(const char *s) {
    size_t n = strlen(s);
    return n > 4 && (!_strnicmp(s + n - 4, ".bmp", 4) || !_strnicmp(s + n - 4, ".tga", 4) || !_strnicmp(s + n - 4, ".png", 4));
}
static void add_name(const char *s, size_t max) {
    char k[132];
    size_t i = 0;
    for (; i < max && i < sizeof k - 1 && s[i]; i++) k[i] = s[i] == '\\' ? '/' : (char)tolower((unsigned char)s[i]);
    k[i] = 0;
    if (!is_picture(k)) return;
    for (int j = 0; j < g_nnames; j++) if (!strcmp(g_names[j].name, k)) return;
    g_names = realloc(g_names, sizeof *g_names * (size_t)(g_nnames + 1));
    strcpy(g_names[g_nnames++].name, k);
}
static void list_names(void) {
    for (int32_t i = 0; g_bmpd && i < g_bmpd_count; i++) add_name((const char *)g_bmpd + 4 + (size_t)i * BMPD_STRIDE, 0x54);
    for (int32_t i = 0; i < g_lnk_count; i++) add_name((const char *)g_lnk + 4 + (size_t)i * LNK_STRIDE, 0x80);
}

// ── progress ────────────────────────────────────────────────────────────────────────────────────────────────────
static const char *g_progress;
static void progress(double frac, const char *fmt, ...) {
    char msg[256];
    va_list ap; va_start(ap, fmt); vsnprintf(msg, sizeof msg, fmt, ap); va_end(ap);
    if (frac < 0) frac = 0;
    if (frac > 1) frac = 1;
    printf("%5.1f%% %s\n", frac * 100, msg);
    fflush(stdout);
    if (!g_progress) return;
    char tmp[1100];
    snprintf(tmp, sizeof tmp, "%s.tmp", g_progress);
    FILE *f = fopen(tmp, "w");
    if (!f) return;
    fprintf(f, "%.4f\t%s\n", frac, msg);
    fclose(f);
    remove(g_progress);
    rename(tmp, g_progress);
}
static double now(void) {
#ifdef _WIN32
    LARGE_INTEGER f, c; QueryPerformanceFrequency(&f); QueryPerformanceCounter(&c); return (double)c.QuadPart / f.QuadPart;
#else
    struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec + t.tv_nsec * 1e-9;
#endif
}

// ── dynamic libraries ───────────────────────────────────────────────────────────────────────────────────────────
#ifdef _WIN32
static void *lib_open(const char *dir, const char *name) {
    char p[1100];
    if (dir) { path_join(p, sizeof p, dir, name); HMODULE h = LoadLibraryExA(p, NULL, LOAD_WITH_ALTERED_SEARCH_PATH); if (h) return h; }
    return LoadLibraryA(name);
}
static void *lib_sym(void *h, const char *s) { return (void *)GetProcAddress((HMODULE)h, s); }
#else
#include <dlfcn.h>
static void *lib_open(const char *dir, const char *name) {
    char p[1100];
    if (dir) { path_join(p, sizeof p, dir, name); void *h = dlopen(p, RTLD_NOW); if (h) return h; }
    return dlopen(name, RTLD_NOW);
}
static void *lib_sym(void *h, const char *s) { return dlsym(h, s); }
#endif

// ── Vulkan devices (vulkan-1.dll / libvulkan.so.1): what the user's PC can run the model on ──────────────────────
typedef struct { int sType; const void *pNext; const char *app; uint32_t appv; const char *eng; uint32_t engv; uint32_t api; } vk_app_t;
typedef struct { int sType; const void *pNext; uint32_t flags; const vk_app_t *app; uint32_t nl; const char *const *l; uint32_t ne; const char *const *e; } vk_inst_t;
typedef struct { char name[256]; int type; } gpu_t;   // type: 1 integrated, 2 discrete, 3 virtual, 4 cpu (software)
static gpu_t g_gpus[8];
static int g_ngpu;
static void vk_list(void) {
#ifdef _WIN32
    void *h = lib_open(NULL, "vulkan-1.dll");
#else
    void *h = lib_open(NULL, "libvulkan.so.1");
#endif
    if (!h) return;
    typedef int (*create_fn)(const vk_inst_t *, const void *, void **);
    typedef int (*enum_fn)(void *, uint32_t *, void **);
    typedef void (*props_fn)(void *, void *);
    typedef void (*destroy_fn)(void *, const void *);
    create_fn create = (create_fn)lib_sym(h, "vkCreateInstance");
    enum_fn enumd = (enum_fn)lib_sym(h, "vkEnumeratePhysicalDevices");
    props_fn props = (props_fn)lib_sym(h, "vkGetPhysicalDeviceProperties");
    destroy_fn destroy = (destroy_fn)lib_sym(h, "vkDestroyInstance");
    if (!create || !enumd || !props || !destroy) return;
    vk_app_t app = { 0, NULL, "rml-hd", 1, "rml-hd", 1, (1u << 22) | (1u << 12) };   // Vulkan 1.1
    vk_inst_t ci = { 1, NULL, 0, &app, 0, NULL, 0, NULL };
    void *inst = NULL;
    if (create(&ci, NULL, &inst) != 0 || !inst) return;
    void *devs[8]; uint32_t n = 8;
    if (enumd(inst, &n, devs) >= 0)
        for (uint32_t i = 0; i < n && i < 8; i++) {
            static uint8_t pr[4096];   // VkPhysicalDeviceProperties: api, driver, vendor, device, type @16, name @20
            memset(pr, 0, sizeof pr);
            props(devs[i], pr);
            memcpy(g_gpus[g_ngpu].name, pr + 20, 255);
            g_gpus[g_ngpu].type = *(int *)(pr + 16);
            g_ngpu++;
        }
    destroy(inst, NULL);
}
static int has_gpu(void) { for (int i = 0; i < g_ngpu; i++) if (g_gpus[i].type >= 1 && g_gpus[i].type <= 3) return 1; return 0; }

// ── ncnn (ncnn.dll / libncnn.so beside rml-hd, loaded at run time; C API) ─────────────────────────────────────────
typedef void *np;
static struct {
    const char *(*version)(void);
    np (*net_create)(void); void (*net_destroy)(np); np (*net_opt)(np);
    void (*opt_vk)(np, int); void (*opt_threads)(np, int);
    int (*load_param)(np, const char *); int (*load_model)(np, const char *);
    np (*ex_create)(np); void (*ex_destroy)(np);
    int (*ex_input)(np, const char *, np); int (*ex_extract)(np, const char *, np *);
    np (*from_roi)(const unsigned char *, int, int, int, int, int, int, int, int, np);
    void (*mat_destroy)(np); void (*norm)(np, const float *, const float *);
    int (*mat_w)(np); int (*mat_h)(np); int (*mat_c)(np); void *(*mat_ch)(np, int);
} N;
static np g_net;
static int g_use_gpu, g_tile = 192;
static const char *g_bindir;
#define PIX_RGBA2RGB (4 | (1 << 16))
#define PIX_GRAY2RGB (3 | (1 << 16))
static int ncnn_load(void) {
#ifdef _WIN32
    void *h = lib_open(g_bindir, "ncnn.dll");
#else
    void *h = lib_open(g_bindir, "libncnn.so.1");
    if (!h) h = lib_open(g_bindir, "libncnn.so");
#endif
    if (!h) return 0;
#define S(f, n) if (!(*(void **)&N.f = lib_sym(h, n))) return 0
    S(version, "ncnn_version"); S(net_create, "ncnn_net_create"); S(net_destroy, "ncnn_net_destroy");
    S(net_opt, "ncnn_net_get_option"); S(opt_vk, "ncnn_option_set_use_vulkan_compute");
    S(opt_threads, "ncnn_option_set_num_threads"); S(load_param, "ncnn_net_load_param"); S(load_model, "ncnn_net_load_model");
    S(ex_create, "ncnn_extractor_create"); S(ex_destroy, "ncnn_extractor_destroy"); S(ex_input, "ncnn_extractor_input");
    S(ex_extract, "ncnn_extractor_extract"); S(from_roi, "ncnn_mat_from_pixels_roi"); S(mat_destroy, "ncnn_mat_destroy");
    S(norm, "ncnn_mat_substract_mean_normalize"); S(mat_w, "ncnn_mat_get_w"); S(mat_h, "ncnn_mat_get_h");
    S(mat_c, "ncnn_mat_get_c"); S(mat_ch, "ncnn_mat_get_channel_data");
#undef S
    return 1;
}
static int cpu_threads(void) {
#ifdef _WIN32
    SYSTEM_INFO si; GetSystemInfo(&si); return (int)si.dwNumberOfProcessors;
#else
    long n = sysconf(_SC_NPROCESSORS_ONLN); return n > 0 ? (int)n : 4;
#endif
}
static const char *g_models, *g_model = "realesr-animevideov3";
static int g_scale = 2;
static int net_open(int gpu) {
    if (g_net) { N.net_destroy(g_net); g_net = NULL; }
    char name[128], p[1100], m[1100];
    if (!strncmp(g_model, "realesr-animevideov3", 20)) snprintf(name, sizeof name, "realesr-animevideov3-x%d", g_scale);
    else snprintf(name, sizeof name, "%s", g_model);
    path_join(p, sizeof p, g_models, name); strcat(p, ".param");
    path_join(m, sizeof m, g_models, name); strcat(m, ".bin");
    g_net = N.net_create();
    np o = N.net_opt(g_net);
    N.opt_vk(o, gpu);
    N.opt_threads(o, gpu ? 1 : cpu_threads());
    if (N.load_param(g_net, p) != 0 || N.load_model(g_net, m) != 0) { fprintf(stderr, "rml-hd: cannot load the model %s\n", p); return 0; }
    g_use_gpu = gpu;
    g_tile = gpu ? 192 : 96;
    return 1;
}
// one channel set through the model: src = w×h pixels of type `pix` (RGBA → its RGB, or GRAY → RGB); out = (w·s)×(h·s)
// RGB(A) written into dst at its channels (alpha_only: dst[3] = the mean of the three outputs)
typedef void (*tick_fn)(double done);
static int run_tiles(const uint8_t *src, int stride, int pix, int w, int h, uint8_t *dst, int alpha_only, tick_fn tick) {
    const int P = 10, s = g_scale, T = g_tile, W = w * s;
    static const float nv[3] = { 1 / 255.f, 1 / 255.f, 1 / 255.f };
    int ntx = (w + T - 1) / T, nty = (h + T - 1) / T, k = 0;
    for (int ty = 0; ty < nty; ty++) for (int tx = 0; tx < ntx; tx++, k++) {
        int x0 = tx * T, y0 = ty * T, x1 = x0 + T < w ? x0 + T : w, y1 = y0 + T < h ? y0 + T : h;
        int px0 = x0 - P < 0 ? 0 : x0 - P, py0 = y0 - P < 0 ? 0 : y0 - P;
        int px1 = x1 + P > w ? w : x1 + P, py1 = y1 + P > h ? h : y1 + P;
        // a GPU now and then hands back a tile with a block of NaN / zeros (Intel UHD 630, the last partial tile column,
        // only some pictures of a batch; the start-up self-test passed): black where the input is not dark = run the
        // tile again (twice at most)
        int dark_in = 0, cpp = (pix & 0xffff) == 4 ? 4 : 3;
        if (!alpha_only) for (int y = y0; y < y1; y++) for (int x = x0; x < x1; x++) {   // (the alpha pass: 1 channel)
            const uint8_t *q = src + (size_t)y * stride + (size_t)x * cpp;
            if (q[0] + q[1] + q[2] < 8) dark_in++;
        }
        np ex = NULL, out = NULL;
        const float *c[3] = { NULL, NULL, NULL };
        int ow = 0;
        for (int attempt = 0; ; attempt++) {
            np in = N.from_roi(src, pix, w, h, stride, px0, py0, px1 - px0, py1 - py0, NULL);
            if (!in) return 0;
            N.norm(in, NULL, nv);
            ex = N.ex_create(g_net); out = NULL;
            int ok = N.ex_input(ex, "data", in) == 0 && N.ex_extract(ex, "output", &out) == 0 && out;
            N.mat_destroy(in);
            if (!ok || N.mat_c(out) != 3) { N.ex_destroy(ex); if (out) N.mat_destroy(out); return 0; }
            ow = N.mat_w(out);
            c[0] = N.mat_ch(out, 0); c[1] = N.mat_ch(out, 1); c[2] = N.mat_ch(out, 2);
            if (alpha_only || attempt == 2) break;
            int zero = 0, nan = 0;
            for (int y = y0 * s; y < y1 * s; y++) for (int x = x0 * s; x < x1 * s; x++) {
                int o = (y - py0 * s) * ow + (x - px0 * s);
                if (c[0][o] != c[0][o] || c[1][o] != c[1][o] || c[2][o] != c[2][o]) nan++;
                else if (c[0][o] < 0.002f && c[1][o] < 0.002f && c[2][o] < 0.002f) zero++;
            }
            if (!nan && zero <= dark_in * s * s * 2 + 256) break;
            fprintf(stderr, "rml-hd: a tile came back with %d NaN + %d black pixels (input %d dark): again\n", nan, zero, dark_in);
            N.mat_destroy(out); N.ex_destroy(ex);
        }
        for (int y = y0 * s; y < y1 * s; y++) {
            int oy = y - py0 * s;
            for (int x = x0 * s; x < x1 * s; x++) {
                int ox = x - px0 * s;
                uint8_t *d = dst + 4 * ((size_t)y * W + x);
                if (alpha_only) {
                    float v = (c[0][oy * ow + ox] + c[1][oy * ow + ox] + c[2][oy * ow + ox]) * (255.f / 3);
                    d[3] = (uint8_t)(v < 0 ? 0 : v > 255 ? 255 : v + 0.5f);
                } else for (int q = 0; q < 3; q++) {
                    float v = c[q][oy * ow + ox] * 255.f;
                    d[q] = (uint8_t)(!(v > 0) ? 0 : v > 255 ? 255 : v + 0.5f);   // (NaN → 0, defined)
                }
            }
        }
        N.mat_destroy(out);
        N.ex_destroy(ex);
        if (tick) tick((double)(k + 1) / (ntx * nty));
    }
    return 1;
}
// a picture through the model: RGB always, alpha too unless opaque → malloc'd (w·s)×(h·s) RGBA
static uint8_t *upscale(const uint8_t *rgba, int w, int h, int opaque, tick_fn tick) {
    int W = w * g_scale, H = h * g_scale;
    uint8_t *dst = malloc((size_t)W * H * 4);
    if (!dst) return NULL;
    if (!run_tiles(rgba, w * 4, PIX_RGBA2RGB, w, h, dst, 0, tick)) { free(dst); return NULL; }
    if (opaque) { for (size_t i = 0; i < (size_t)W * H; i++) dst[4 * i + 3] = 255; return dst; }
    uint8_t *a = malloc((size_t)w * h);
    for (size_t i = 0; i < (size_t)w * h; i++) a[i] = rgba[4 * i + 3];
    int ok = run_tiles(a, w, PIX_GRAY2RGB, w, h, dst, 1, NULL);
    free(a);
    if (!ok) { free(dst); return NULL; }
    return dst;
}

// ── the classic engine (no usable GPU): Lanczos-3 ×N, then a sharpen clamped to each pixel's 3×3 range (no halos) ─
#include <math.h>
static float lanczos3(float x) {
    if (x == 0) return 1;
    if (x <= -3 || x >= 3) return 0;
    float px = 3.14159265f * x;
    return 3 * sinf(px) * sinf(px / 3) / (px * px);
}
// one axis: n source samples (stride ss) → n·s outputs (stride ds), 4 channels float
static void resample_line(const float *src, int n, int ss, float *dst, int ds, int sc) {
    for (int o = 0; o < n * sc; o++) {
        float c = (o + 0.5f) / sc - 0.5f, acc[4] = { 0, 0, 0, 0 }, wsum = 0;
        int i0 = (int)floorf(c) - 2;
        for (int i = i0; i < i0 + 6; i++) {
            float w = lanczos3(c - i);
            int k = i < 0 ? 0 : i >= n ? n - 1 : i;
            for (int q = 0; q < 4; q++) acc[q] += w * src[(size_t)k * ss + q];
            wsum += w;
        }
        for (int q = 0; q < 4; q++) dst[(size_t)o * ds + q] = acc[q] / wsum;
    }
}
static uint8_t *upscale_classic(const uint8_t *rgba, int w, int h, int opaque) {
    int sc = g_scale, W = w * sc, H = h * sc;
    float *a = malloc(sizeof(float) * 4 * (size_t)w * h), *b = malloc(sizeof(float) * 4 * (size_t)W * h);
    float *c = malloc(sizeof(float) * 4 * (size_t)W * H);
    uint8_t *out = malloc((size_t)W * H * 4);
    if (!a || !b || !c || !out) { free(a); free(b); free(c); free(out); return NULL; }
    for (size_t i = 0; i < (size_t)w * h * 4; i++) a[i] = rgba[i];
    for (int y = 0; y < h; y++) resample_line(a + (size_t)y * w * 4, w, 4, b + (size_t)y * W * 4, 4, sc);
    for (int x = 0; x < W; x++) resample_line(b + (size_t)x * 4, h, W * 4, c + (size_t)x * 4, W * 4, sc);
    const float k = 0.5f;   // sharpen amount: out = v + k·(v − mean of the 3×3), kept inside the 3×3's min..max
    for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) for (int q = 0; q < 4; q++) {
        float v = c[((size_t)y * W + x) * 4 + q], mn = v, mx = v, sum = 0;
        for (int dy = -1; dy <= 1; dy++) for (int dx = -1; dx <= 1; dx++) {
            int xx = x + dx < 0 ? 0 : x + dx >= W ? W - 1 : x + dx, yy = y + dy < 0 ? 0 : y + dy >= H ? H - 1 : y + dy;
            float t = c[((size_t)yy * W + xx) * 4 + q];
            sum += t; if (t < mn) mn = t; if (t > mx) mx = t;
        }
        float r = v + k * (v - sum / 9);
        r = r < mn ? mn : r > mx ? mx : r;
        out[((size_t)y * W + x) * 4 + q] = (uint8_t)(r < 0 ? 0 : r > 255 ? 255 : r + 0.5f);
    }
    if (opaque) for (size_t i = 0; i < (size_t)W * H; i++) out[4 * i + 3] = 255;
    free(a); free(b); free(c);
    return out;
}
static int g_classic;   // the engine in use is the classic one

// ── the pixel-art engine (--pixel): hard edges and the exact palette kept; transparent stays transparent ───────────
// Input: RGBA with every transparent pixel exactly 0 (one "colour" for the rules); output: only the input's RGBA
// values (a keyed BMP: alpha 0 or 255).  Retail point-samples the field sprites (POINT mag / min filter in the walker 0x4552d0 at 0x456055, the
// people billboards at 0x456a76: openrecet engine-quirks §51), so sharp only evens the uneven texel widths of a
// non-integer screen scale; mmpx also smooths the stair-steps of diagonals and curves.
enum { PIX_NONE, PIX_SHARP, PIX_MMPX };
static const char *const g_pix_names[] = { "", "pixel-sharp", "pixel-mmpx" };

// MMPX ×2 — "MMPX Style-Preserving Pixel Art Magnification", Morgan McGuire & Mara Gagiu, Journal of Computer
// Graphics Techniques 10(2), 2021 (https://casual-effects.com/research/McGuire2021PixelArt/).  Ported from the
// authors' reference code via its C99 version (github.com/ITotalJustice/mmpx, mmpx.c): Copyright 2020 Morgan McGuire &
// Mara Gagiu, available under the MIT license (permission is hereby granted, free of charge, to deal in the Software
// without restriction, provided the copyright notice and this permission notice are included; the Software is
// provided "as is", without warranty of any kind).  Changes: the border clamp fixed (the C99 clamp() never clamped
// at the maximum), the source accessor made a plain function, output rows written with an explicit stride.
static uint32_t mm_luma(uint32_t c) {
    return (((c >> 16) & 0xff) + ((c >> 8) & 0xff) + (c & 0xff) + 1) * (256 - (c >> 24));
}
#define MM_ALL2(B, a0, a1) ((((B) ^ (a0)) | ((B) ^ (a1))) == 0)
#define MM_ALL3(B, a0, a1, a2) ((((B) ^ (a0)) | ((B) ^ (a1)) | ((B) ^ (a2))) == 0)
#define MM_ALL4(B, a0, a1, a2, a3) ((((B) ^ (a0)) | ((B) ^ (a1)) | ((B) ^ (a2)) | ((B) ^ (a3))) == 0)
#define MM_ANY3(B, a0, a1, a2) ((B) == (a0) || (B) == (a1) || (B) == (a2))
#define MM_NONE2(B, a0, a1) ((B) != (a0) && (B) != (a1))
#define MM_NONE4(B, a0, a1, a2, a3) ((B) != (a0) && (B) != (a1) && (B) != (a2) && (B) != (a3))
static const uint32_t *mm_buf; static int mm_w, mm_h;
static uint32_t mm_src(int x, int y) {
    x = x < 0 ? 0 : x >= mm_w ? mm_w - 1 : x;
    y = y < 0 ? 0 : y >= mm_h ? mm_h - 1 : y;
    return mm_buf[(size_t)y * mm_w + x];
}
static void mmpx_2x(const uint32_t *in, int w, int h, uint32_t *dst) {   // dst = (2w)×(2h)
    mm_buf = in; mm_w = w; mm_h = h;
    const size_t W = (size_t)w * 2;
    for (int y = 0; y < h; y++) {
        uint32_t A = mm_src(-1, y - 1), B = mm_src(0, y - 1), C = mm_src(1, y - 1);
        uint32_t D = mm_src(-1, y), E = mm_src(0, y), F = mm_src(1, y);
        uint32_t G = mm_src(-1, y + 1), H = mm_src(0, y + 1), I = mm_src(1, y + 1);
        uint32_t Q = mm_src(-2, y), R = mm_src(2, y);
        for (int x = 0; x < w; x++) {
            uint32_t J = E, K = E, L = E, M = E;
            if (((A ^ E) | (B ^ E) | (C ^ E) | (D ^ E) | (F ^ E) | (G ^ E) | (H ^ E) | (I ^ E)) != 0) {
                const uint32_t P = mm_src(x, y - 2), S = mm_src(x, y + 2);
                const uint32_t Bl = mm_luma(B), Dl = mm_luma(D), El = mm_luma(E), Fl = mm_luma(F), Hl = mm_luma(H);
                // 1:1 slope rules
                if ((D == B && D != H && D != F) && (El >= Dl || E == A) && MM_ANY3(E, A, C, G) && ((El < Dl) || A != D || E != P || E != Q)) J = D;
                if ((B == F && B != D && B != H) && (El >= Bl || E == C) && MM_ANY3(E, A, C, I) && ((El < Bl) || C != B || E != P || E != R)) K = B;
                if ((H == D && H != F && H != B) && (El >= Hl || E == G) && MM_ANY3(E, A, G, I) && ((El < Hl) || G != H || E != S || E != Q)) L = H;
                if ((F == H && F != B && F != D) && (El >= Fl || E == I) && MM_ANY3(E, C, G, I) && ((El < Fl) || I != H || E != R || E != S)) M = F;
                // intersection rules
                if ((E != F && MM_ALL4(E, C, I, D, Q) && MM_ALL2(F, B, H)) && (F != mm_src(x + 3, y))) K = M = F;
                if ((E != D && MM_ALL4(E, A, G, F, R) && MM_ALL2(D, B, H)) && (D != mm_src(x - 3, y))) J = L = D;
                if ((E != H && MM_ALL4(E, G, I, B, P) && MM_ALL2(H, D, F)) && (H != mm_src(x, y + 3))) L = M = H;
                if ((E != B && MM_ALL4(E, A, C, H, S) && MM_ALL2(B, D, F)) && (B != mm_src(x, y - 3))) J = K = B;
                if (Bl < El && MM_ALL4(E, G, H, I, S) && MM_NONE4(E, A, D, C, F)) J = K = B;
                if (Hl < El && MM_ALL4(E, A, B, C, P) && MM_NONE4(E, D, G, I, F)) L = M = H;
                if (Fl < El && MM_ALL4(E, A, D, G, Q) && MM_NONE4(E, B, C, I, H)) K = M = F;
                if (Dl < El && MM_ALL4(E, C, F, I, R) && MM_NONE4(E, B, A, G, H)) J = L = D;
                // 2:1 slope rules
                if (H != B) {
                    if (H != A && H != E && H != C) {
                        if (MM_ALL3(H, G, F, R) && MM_NONE2(H, D, mm_src(x + 2, y - 1))) L = M;
                        if (MM_ALL3(H, I, D, Q) && MM_NONE2(H, F, mm_src(x - 2, y - 1))) M = L;
                    }
                    if (B != I && B != G && B != E) {
                        if (MM_ALL3(B, A, F, R) && MM_NONE2(B, D, mm_src(x + 2, y + 1))) J = K;
                        if (MM_ALL3(B, C, D, Q) && MM_NONE2(B, F, mm_src(x - 2, y + 1))) K = J;
                    }
                }
                if (F != D) {
                    if (D != I && D != E && D != C) {
                        if (MM_ALL3(D, A, H, S) && MM_NONE2(D, B, mm_src(x + 1, y + 2))) J = L;
                        if (MM_ALL3(D, G, B, P) && MM_NONE2(D, H, mm_src(x + 1, y - 2))) L = J;
                    }
                    if (F != E && F != A && F != G) {
                        if (MM_ALL3(F, C, H, S) && MM_NONE2(F, B, mm_src(x - 1, y + 2))) K = M;
                        if (MM_ALL3(F, I, B, P) && MM_NONE2(F, H, mm_src(x - 1, y - 2))) M = K;
                    }
                }
            }
            uint32_t *o = dst + (size_t)(2 * y) * W + 2 * (size_t)x;
            o[0] = J; o[1] = K; o[W] = L; o[W + 1] = M;
            A = B; B = C; C = mm_src(x + 2, y - 1);
            Q = D; D = E; E = F; F = R; R = mm_src(x + 3, y);
            G = H; H = I; I = mm_src(x + 2, y + 1);
        }
    }
}
// nearest-neighbour resize (integer up, or a pick down from a larger integer multiple): pixel centres map to pixels
static void nearest(const uint32_t *in, int w, int h, uint32_t *out, int W, int H) {
    for (int y = 0; y < H; y++) {
        int sy = (int)(((long long)y * 2 + 1) * h / (2LL * H));
        for (int x = 0; x < W; x++) out[(size_t)y * W + x] = in[(size_t)sy * w + (int)(((long long)x * 2 + 1) * w / (2LL * W))];
    }
}
// keyed: w×h RGBA, transparent pixels (alpha 0) exactly 0; fill: the same picture with transparent pixels dilated
// (their colours = the nearest opaque ones) → malloc'd (w·s)×(h·s) RGBA: the pixel-art result, and every transparent
// output pixel gets fill's colour under it at alpha 0 (a filtered sample at an edge never pulls in black or green)
static uint8_t *upscale_pixel(const uint8_t *keyed, const uint8_t *fill, int w, int h, int mode) {
    int s = g_scale, W = w * s, H = h * s;
    uint32_t *out = malloc((size_t)W * H * 4);
    if (!out) return NULL;
    const uint32_t *in = (const uint32_t *)keyed;   // RGBA bytes as one word: the rules only compare and take luma
    if (mode == PIX_SHARP) nearest(in, w, h, out, W, H);
    else {
        uint32_t *t2 = malloc((size_t)w * h * 16), *t4 = s > 2 ? malloc((size_t)w * h * 64) : NULL;
        if (!t2 || (s > 2 && !t4)) { free(t2); free(t4); free(out); return NULL; }
        mmpx_2x(in, w, h, t2);
        if (s == 2) memcpy(out, t2, (size_t)W * H * 4);
        else {
            mmpx_2x(t2, w * 2, h * 2, t4);
            if (s == 4) memcpy(out, t4, (size_t)W * H * 4);
            else nearest(t4, w * 4, h * 4, out, W, H);   // ×3: picked from ×4
        }
        free(t2); free(t4);
    }
    uint8_t *o = (uint8_t *)out;
    for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) {
        uint8_t *p = o + 4 * ((size_t)y * W + x);
        if (p[3]) continue;
        const uint8_t *f = fill + 4 * ((size_t)(y / s) * w + x / s);
        p[0] = f[0]; p[1] = f[1]; p[2] = f[2];
    }
    return o;
}
static int g_pixel;   // --pixel mode for pictures under a --pixel-include prefix

// a test picture through the engine: 0 = wrong output (a GPU driver that loses the device returns zeros), else the
// seconds per megapixel of input
static double selftest(void) {
    const int n = 96;
    uint8_t *px = malloc(n * n * 4);
    long sum = 0;
    for (int y = 0; y < n; y++) for (int x = 0; x < n; x++) {
        uint8_t *p = px + 4 * (y * n + x);
        p[0] = (uint8_t)(x * 2 + 20); p[1] = (uint8_t)(y * 2 + 10); p[2] = (uint8_t)((x ^ y) & 0x7f) + 60; p[3] = 255;
        sum += p[0] + p[1] + p[2];
    }
    double t0 = now();
    uint8_t *o = upscale(px, n, n, 1, NULL);   // warm-up (shader compile / pipeline cache)
    free(o);
    t0 = now();
    o = upscale(px, n, n, 1, NULL);
    double dt = now() - t0;
    free(px);
    if (!o) return 0;
    long osum = 0;
    int N2 = n * g_scale;
    for (int i = 0; i < N2 * N2; i++) osum += o[4 * i] + o[4 * i + 1] + o[4 * i + 2];
    free(o);
    double m0 = (double)sum / (n * n), m1 = (double)osum / (N2 * N2);
    if (m1 < m0 * 0.8 || m1 > m0 * 1.2) return 0;
    return dt / ((double)n * n / 1e6);
}
// open the engine on the best device that gives correct pictures; prints the choice; 0 = none
static int g_ai_cpu;    // --cpu-ai: the model on the CPU instead of the classic engine when there is no usable GPU
static double engine_start(int force_cpu, int verbose) {
    if (!ncnn_load()) {
        if (g_ai_cpu) { printf("none ncnn library not found\n"); return 0; }
        g_classic = 1;
        if (verbose) printf("classic (ncnn library not found)\t2 s/MP\n");
        return 2.0;
    }
    vk_list();
    double spm = 0;
    if (!force_cpu && has_gpu() && net_open(1)) {
        spm = selftest();
        if (spm > 0) {
            const char *nm = "?";
            for (int i = 0; i < g_ngpu; i++) if (g_gpus[i].type == 2) { nm = g_gpus[i].name; break; }
            if (!strcmp(nm, "?")) for (int i = 0; i < g_ngpu; i++) if (g_gpus[i].type >= 1 && g_gpus[i].type <= 3) { nm = g_gpus[i].name; break; }
            if (verbose) printf("gpu %s\t%.2f s/MP\n", nm, spm);
            return spm;
        }
        if (verbose) printf("# the GPU gave a wrong picture: using the CPU\n");
    }
    if (!g_ai_cpu) {   // no usable GPU: the classic engine (AI on a CPU runs ~1–3 min per megapixel)
        g_classic = 1;
        if (verbose) printf("classic (no usable GPU: Lanczos-3 + sharpen; --cpu-ai for the model on the CPU)\t2 s/MP\n");
        return 2.0;
    }
    if (!net_open(0)) return 0;
    spm = selftest();
    if (spm > 0 && verbose) printf("cpu %d threads\t%.2f s/MP\n", cpu_threads(), spm);
    return spm;
}

// ── build ───────────────────────────────────────────────────────────────────────────────────────────────────────
typedef struct { char name[132]; uint32_t crc; int w, h, x0, y0, cw, ch, opaque, keyed, pix; double mp; } job_t;
#define MAXINC 32
static const char *g_inc[MAXINC], *g_exc[MAXINC], *g_pinc[MAXINC];
static int g_ninc, g_nexc, g_npinc;
static const char *g_widen;   // --widen DIR
static int pixel_mode(const char *name) {   // the pixel-art engine's mode for this picture, PIX_NONE = the model's
    for (int i = 0; g_pixel && i < g_npinc; i++) if (!strncmp(name, g_pinc[i], strlen(g_pinc[i]))) return g_pixel;
    return PIX_NONE;
}
static int wanted(const char *name) {
    int ok = !g_ninc;
    for (int i = 0; i < g_ninc; i++) if (!strncmp(name, g_inc[i], strlen(g_inc[i]))) ok = 1;
    for (int i = 0; i < g_nexc; i++) if (!strncmp(name, g_exc[i], strlen(g_exc[i]))) ok = 0;
    return ok;
}
// the manifest: "<name> <crc> <scale> <model> <w> <h>" per line
typedef struct { char name[132]; uint32_t crc; int scale; char model[64]; char line[512]; } man_t;
static man_t *g_man; static int g_nman;
static void manifest_load(const char *out) {
    char p[1100], line[512];
    path_join(p, sizeof p, out, "manifest.txt");
    FILE *f = fopen(p, "r");
    if (!f) return;
    while (fgets(line, sizeof line, f)) {
        man_t m; memset(&m, 0, sizeof m);
        if (sscanf(line, "%131s %x %d %63s", m.name, &m.crc, &m.scale, m.model) == 4) {
            snprintf(m.line, sizeof m.line, "%s", line);
            g_man = realloc(g_man, sizeof *g_man * (size_t)(g_nman + 1));
            g_man[g_nman++] = m;
        }
    }
    fclose(f);
}
// up to date = the picture's last manifest line (a later build of the picture appends) has its CRC, scale and engine
static int manifest_has(const char *name, uint32_t crc, const char *engine) {
    const man_t *last = NULL;
    for (int i = 0; i < g_nman; i++) if (!strcmp(g_man[i].name, name)) last = &g_man[i];
    return last && last->crc == crc && last->scale == g_scale && !strcmp(last->model, engine);
}
// --prune: the outputs of pictures this run does not want are deleted, their manifest lines dropped
static void manifest_prune(const char *out) {
    int drop = 0;
#define KEEP(n) (strncmp(n, "widebg/", 7) ? wanted(n) : g_widen != NULL)   // --widen's entries: kept while it is given
    for (int i = 0; i < g_nman; i++) if (!KEEP(g_man[i].name)) drop++;
    if (!drop) return;
    char mp[1100], tmp[1110];
    path_join(mp, sizeof mp, out, "manifest.txt");
    snprintf(tmp, sizeof tmp, "%s.tmp", mp);
    FILE *f = fopen(tmp, "w");
    if (!f) return;
    int k = 0, removed = 0;
    for (int i = 0; i < g_nman; i++) {
        if (KEEP(g_man[i].name)) { fputs(g_man[i].line, f); g_man[k++] = g_man[i]; continue; }
        char dst[1300];
        path_join(dst, sizeof dst, out, g_man[i].name);
        strcat(dst, ".png");
        if (remove(dst) == 0) removed++;
    }
    fclose(f);
    g_nman = k;
    remove(mp);
    rename(tmp, mp);
    printf("# pruned %d pictures this build does not want\n", removed);
}
static void dilate(uint8_t *px, int w, int h) {   // transparent pixels take the mean of opaque / filled neighbours
    uint8_t *known = malloc((size_t)w * h), *next = malloc((size_t)w * h);
    long sr = 0, sg = 0, sb = 0, sn = 0;
    for (int i = 0; i < w * h; i++) {
        known[i] = px[4 * i + 3] > 0;
        if (known[i]) { sr += px[4 * i]; sg += px[4 * i + 1]; sb += px[4 * i + 2]; sn++; }
    }
    for (int pass = 0; pass < 24; pass++) {
        int changed = 0;
        memcpy(next, known, (size_t)w * h);
        for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) {
            int i = y * w + x;
            if (known[i]) continue;
            int r = 0, g = 0, b = 0, n = 0;
            for (int dy = -1; dy <= 1; dy++) for (int dx = -1; dx <= 1; dx++) {
                int xx = x + dx, yy = y + dy;
                if (xx < 0 || yy < 0 || xx >= w || yy >= h || !known[yy * w + xx]) continue;
                int j = yy * w + xx; r += px[4 * j]; g += px[4 * j + 1]; b += px[4 * j + 2]; n++;
            }
            if (n) { px[4 * i] = (uint8_t)(r / n); px[4 * i + 1] = (uint8_t)(g / n); px[4 * i + 2] = (uint8_t)(b / n); next[i] = 1; changed = 1; }
        }
        memcpy(known, next, (size_t)w * h);
        if (!changed) break;
    }
    for (int i = 0; i < w * h; i++) if (!known[i] && sn) { px[4 * i] = (uint8_t)(sr / sn); px[4 * i + 1] = (uint8_t)(sg / sn); px[4 * i + 2] = (uint8_t)(sb / sn); }
    free(known); free(next);
}
// a picture's pixels with the colour key applied (BMP: pure green = transparent, as D3DX's key)
static uint8_t *load_keyed(const char *name, int keyed, int *w, int *h, uint32_t *crc) {
    size_t n = 0;
    uint8_t *b = game_read(name, &n);
    if (!b) return NULL;
    if (crc) *crc = crc32(b, n);
    int c;
    uint8_t *px = stbi_load_from_memory(b, (int)n, w, h, &c, 4);
    free(b);
    if (!px) return NULL;
    if (keyed) for (size_t i = 0; i < (size_t)*w * *h; i++) {
        uint8_t *p = px + 4 * i;
        if (p[0] == 0 && p[1] == 255 && p[2] == 0) p[3] = 0;
    }
    return px;
}

static double g_done_mp, g_total_mp, g_cur_mp;
static double g_t0;
static void tick(double f) {
    double done = g_done_mp + f * g_cur_mp, el = now() - g_t0;
    double left = done > 0.05 ? el * (g_total_mp - done) / done : -1;
    char eta[48] = "";
    if (left >= 90) snprintf(eta, sizeof eta, ", about %.0f min left", left / 60);
    else if (left >= 0) snprintf(eta, sizeof eta, ", under 2 min left");
    progress(done / g_total_mp, g_total_mp < 10 ? "upscaling %.1f / %.1f MP%s" : "upscaling %.0f / %.0f MP%s", done, g_total_mp, eta);
}

static int g_prune;

// ── --widen: HD wide-background strips, upscaled together with the picture they continue ─────────────────────────
typedef struct { char path[132], left[160], right[160]; int rect[4], inset; uint32_t crc; double mp; } wjob_t;
static wjob_t *g_wj; static int g_nwj;
static const char *base_name(const char *p) { const char *b = p; for (; *p; p++) if (*p == '/' || *p == '\\') b = p + 1; return b; }
static uint8_t *load_rgba(const char *file, int *w, int *h) {
    size_t n = 0;
    uint8_t *b = slurp(file, &n);
    if (!b) return NULL;
    int c;
    uint8_t *px = stbi_load_from_memory(b, (int)n, w, h, &c, 4);
    free(b);
    return px;
}
static void widen_list(const char *model_engine) {
    char ix[1100], line[600];
    path_join(ix, sizeof ix, g_widen, "index.txt");
    FILE *f = fopen(ix, "r");
    if (!f) { fprintf(stderr, "rml-hd: --widen: no %s\n", ix); return; }
    while (fgets(line, sizeof line, f)) {
        wjob_t j; memset(&j, 0, sizeof j);
        if (line[0] == '#' || sscanf(line, "%131s %159s %159s", j.path, j.left, j.right) != 3) continue;
        j.rect[2] = 640; j.rect[3] = 480;
        char *rest = line;
        for (int k = 0; k < 3; k++) { rest += strspn(rest, " \t"); rest += strcspn(rest, " \t\r\n"); }
        int x, y, w, h;
        if (sscanf(rest, "%d %d %d %d", &x, &y, &w, &h) == 4) { j.rect[0] = x; j.rect[1] = y; j.rect[2] = w; j.rect[3] = h; }
        const char *in = strstr(rest, "inset=");
        if (in) j.inset = atoi(in + 6);
        // the CRC covers the picture, both strips and the line (a changed inset / rect rebuilds)
        size_t n = 0;
        uint8_t *b = game_read(j.path, &n);
        if (!b) { fprintf(stderr, "rml-hd: --widen: %s: not in the game\n", j.path); continue; }
        j.crc = crc32(b, n) ^ crc32((const uint8_t *)line, strlen(line));
        free(b);
        int ok = 1;
        for (int s = 0; s < 2 && ok; s++) {
            char fp[1300];
            path_join(fp, sizeof fp, g_widen, s ? j.right : j.left);
            size_t m = 0;
            uint8_t *sb = slurp(fp, &m);
            if (!sb) { ok = 0; break; }
            j.crc = j.crc * 31u ^ crc32(sb, m);
            free(sb);
        }
        if (!ok) { fprintf(stderr, "rml-hd: --widen: %s: a strip file is missing\n", j.path); continue; }
        char key[200];
        snprintf(key, sizeof key, "widebg/%s", base_name(j.left));
        if (manifest_has(key, j.crc, model_engine)) continue;
        j.mp = (double)(j.rect[2] + 2 * 240) * j.rect[3] / 1e6;
        g_wj = realloc(g_wj, sizeof *g_wj * (size_t)(g_nwj + 1));
        g_wj[g_nwj++] = j;
    }
    fclose(f);
}
// one strip pair: 0 = written
static int widen_one(const char *out, const wjob_t *j, const char *model_engine, const char *manifest) {
    int pw = 0, ph = 0, lw = 0, lh = 0, rw = 0, rh = 0;
    uint8_t *pic = load_keyed(j->path, 0, &pw, &ph, NULL);
    char fl[1300], fr[1300];
    path_join(fl, sizeof fl, g_widen, j->left);
    path_join(fr, sizeof fr, g_widen, j->right);
    uint8_t *L = load_rgba(fl, &lw, &lh), *R = load_rgba(fr, &rw, &rh);
    int x0 = j->rect[0], y0 = j->rect[1], w = j->rect[2], h = j->rect[3], k = j->inset, rc = 1;
    if (!pic || !L || !R) fprintf(stderr, "rml-hd: --widen: %s: cannot decode\n", j->path);
    else if (lh != h || rh != h || x0 + w > pw || y0 + h > ph || 2 * k >= w || k > lw || k > rw)
        fprintf(stderr, "rml-hd: --widen: %s: strips %dx%d / %dx%d do not fit the picture's %dx%d (native-scale strips)\n",
                j->path, lw, lh, rw, rh, w, h);
    else {
        int W = lw + (w - 2 * k) + rw;
        uint8_t *c = malloc((size_t)W * h * 4);
        for (int y = 0; y < h; y++) {
            uint8_t *row = c + (size_t)y * W * 4;
            memcpy(row, L + (size_t)y * lw * 4, (size_t)lw * 4);
            memcpy(row + (size_t)lw * 4, pic + ((size_t)(y + y0) * pw + x0 + k) * 4, (size_t)(w - 2 * k) * 4);
            memcpy(row + (size_t)(lw + w - 2 * k) * 4, R + (size_t)y * rw * 4, (size_t)rw * 4);
        }
        for (size_t i = 0; i < (size_t)W * h; i++) c[4 * i + 3] = 255;
        g_cur_mp = (double)W * h / 1e6;
        uint8_t *up = g_classic ? upscale_classic(c, W, h, 1) : upscale(c, W, h, 1, tick);
        free(c);
        if (up) {
            int S = g_scale, H = h * S;
            rc = 0;
            for (int side = 0; side < 2; side++) {
                int sx = side ? (lw + w - 2 * k) * S : 0, sw = (side ? rw : lw) * S;
                uint8_t *o = malloc((size_t)sw * H * 4);
                for (int y = 0; y < H; y++) memcpy(o + (size_t)y * sw * 4, up + ((size_t)y * W * S + sx) * 4, (size_t)sw * 4);
                char dst[1400];
                snprintf(dst, sizeof dst, "%s%cwidebg%c%s.png", out, SEP, SEP, base_name(side ? j->right : j->left));
                mkdirs(dst);
                stbi_write_png_compression_level = 6;
                if (!stbi_write_png(dst, sw, H, 4, o, sw * 4)) rc = 1;
                free(o);
            }
            free(up);
            if (!rc) {
                FILE *mf = fopen(manifest, "a");
                if (mf) {   // both strips listed (--prune without --widen deletes both); the left one is the up-to-date key
                    fprintf(mf, "widebg/%s %08x %d %s %d %d\n", base_name(j->right), j->crc, g_scale, model_engine, W, h);
                    fprintf(mf, "widebg/%s %08x %d %s %d %d\n", base_name(j->left), j->crc, g_scale, model_engine, W, h);
                    fclose(mf);
                }
            }
        }
    }
    if (pic) stbi_image_free(pic);
    if (L) stbi_image_free(L);
    if (R) stbi_image_free(R);
    return rc;
}

static int build(const char *out, int list_only, int force_cpu) {
    archives_open();
    list_names();
    manifest_load(out);
    mkdirs(out);
    if (g_prune && !list_only) manifest_prune(out);
    int need_model = g_widen != NULL;   // the model / classic engine only when a wanted picture is not a pixel-art one
    for (int i = 0; i < g_nnames; i++) if (wanted(g_names[i].name) && !pixel_mode(g_names[i].name)) need_model = 1;
    if (need_model && !g_models && !list_only) die("--models DIR is needed");
    double spm = list_only || !need_model ? 1 : engine_start(force_cpu, 1);   // first: the engine decides what is up to date
    if (spm <= 0) { progress(0, "no way to run the upscaler on this PC"); return 3; }
    const char *model_engine = g_classic ? "classic" : g_model;
    job_t *jobs = NULL; int nj = 0, nskip = 0, npix = 0;
    double total = 0;
    for (int i = 0; i < g_nnames; i++) {
        const char *name = g_names[i].name;
        if (!wanted(name)) continue;
        job_t j; memset(&j, 0, sizeof j);
        snprintf(j.name, sizeof j.name, "%s", name);
        j.keyed = strlen(name) > 4 && !strcmp(name + strlen(name) - 4, ".bmp");
        j.pix = pixel_mode(name);
        int w, h;
        uint8_t *px = load_keyed(name, j.keyed, &w, &h, &j.crc);
        if (!px) { fprintf(stderr, "rml-hd: %s: cannot read / decode\n", name); continue; }
        if (manifest_has(name, j.crc, j.pix ? g_pix_names[j.pix] : model_engine)) { nskip++; stbi_image_free(px); continue; }
        j.w = w; j.h = h;
        int x0 = w, y0 = h, x1 = -1, y1 = -1, opaque = 1;
        for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) {
            uint8_t a = px[4 * ((size_t)y * w + x) + 3];
            if (a < 255) opaque = 0;
            if (a) { if (x < x0) x0 = x; if (x > x1) x1 = x; if (y < y0) y0 = y; if (y > y1) y1 = y; }
        }
        stbi_image_free(px);
        if (x1 < 0) continue;   // fully transparent
        const int pad = 8;
        j.x0 = x0 - pad < 0 ? 0 : x0 - pad; j.y0 = y0 - pad < 0 ? 0 : y0 - pad;
        j.cw = (x1 + pad >= w ? w - 1 : x1 + pad) - j.x0 + 1; j.ch = (y1 + pad >= h ? h - 1 : y1 + pad) - j.y0 + 1;
        j.opaque = opaque;
        j.mp = (double)j.cw * j.ch / 1e6 * (opaque ? 1 : 2);   // the alpha is a second pass
        if (j.pix) { j.mp *= 0.005; npix++; }                  // the pixel-art engine: ~200× faster than classic
        total += j.mp;
        jobs = realloc(jobs, sizeof *jobs * (size_t)(nj + 1));
        jobs[nj++] = j;
    }
    if (g_widen) widen_list(model_engine);
    for (int i = 0; i < g_nwj; i++) total += g_wj[i].mp;
    if (list_only) {
        for (int i = 0; i < g_nwj; i++) printf("widebg %s %s %s inset %d\n", g_wj[i].path, g_wj[i].left, g_wj[i].right, g_wj[i].inset);
        for (int i = 0; i < nj; i++) printf("%s %dx%d crop %d,%d %dx%d%s%s%s%s\n", jobs[i].name, jobs[i].w, jobs[i].h, jobs[i].x0, jobs[i].y0, jobs[i].cw, jobs[i].ch, jobs[i].keyed ? " keyed" : "", jobs[i].opaque ? " opaque" : "", jobs[i].pix ? " " : "", g_pix_names[jobs[i].pix]);
        printf("%d pictures to do (%.1f MP of model work), %d up to date\n", nj, total, nskip);
        return 0;
    }
    g_total_mp = total > 0 ? total : 1;
    char eng[96];
    snprintf(eng, sizeof eng, "%s%s%s", nj == npix ? "" : g_classic ? "classic filter" : g_use_gpu ? "AI on the GPU" : "AI on the CPU",
             npix && nj != npix ? " + " : "", npix ? "pixel-art filter" : nj ? "" : "nothing to do");
    if (g_nwj && nj == npix) snprintf(eng, sizeof eng, "%s", g_classic ? "classic filter" : g_use_gpu ? "AI on the GPU" : "AI on the CPU");
    progress(0, "%d pictures to upscale x%d (%s, about %.0f min), %d up to date", nj + g_nwj, g_scale, eng, spm * total / 60 + 0.5, nskip);
    char mp[1100];
    path_join(mp, sizeof mp, out, "manifest.txt");
    int failed = 0;
    g_t0 = now();
    for (int i = 0; i < nj; i++) {
        job_t *j = &jobs[i];
        int w, h;
        uint8_t *px = load_keyed(j->name, j->keyed, &w, &h, NULL);
        if (!px) { failed++; continue; }
        uint8_t *crop = malloc((size_t)j->cw * j->ch * 4);
        for (int y = 0; y < j->ch; y++)
            memcpy(crop + (size_t)y * j->cw * 4, px + ((size_t)(y + j->y0) * w + j->x0) * 4, (size_t)j->cw * 4);
        stbi_image_free(px);
        uint8_t *keyed = NULL;
        if (j->pix) {   // the pixel-art engine sees every transparent pixel as one value (0)
            keyed = malloc((size_t)j->cw * j->ch * 4);
            for (size_t k = 0; k < (size_t)j->cw * j->ch; k++)
                memcpy(keyed + 4 * k, crop[4 * k + 3] ? crop + 4 * k : (const uint8_t *)"\0\0\0\0", 4);
        }
        if (!j->opaque) dilate(crop, j->cw, j->ch);
        g_cur_mp = j->mp;
        uint8_t *up = j->pix ? upscale_pixel(keyed, crop, j->cw, j->ch, j->pix)
                    : g_classic ? upscale_classic(crop, j->cw, j->ch, j->opaque) : upscale(crop, j->cw, j->ch, j->opaque, tick);
        if (g_classic || j->pix) tick(1);
        free(crop); free(keyed);
        g_done_mp += j->mp;
        if (!up) { failed++; continue; }
        int W = j->w * g_scale, H = j->h * g_scale, cw = j->cw * g_scale, ch = j->ch * g_scale;
        uint8_t *full = calloc((size_t)W * H, 4);
        for (int y = 0; y < ch; y++)
            memcpy(full + ((size_t)(y + j->y0 * g_scale) * W + j->x0 * g_scale) * 4, up + (size_t)y * cw * 4, (size_t)cw * 4);
        free(up);
        for (size_t k = 0; k < (size_t)W * H; k++) {
            uint8_t *p = full + 4 * k;
            if (p[3] < 8) p[3] = 0;
            if (p[0] == 0 && p[1] == 255 && p[2] == 0) p[1] = 254;   // never the colour key (D3DX keys BMP loads)
        }
        char dst[1300];
        path_join(dst, sizeof dst, out, j->name);
        strcat(dst, ".png");
        mkdirs(dst);
        stbi_write_png_compression_level = 6;
        if (!stbi_write_png(dst, W, H, 4, full, W * 4)) failed++;
        else {
            FILE *mf = fopen(mp, "a");
            if (mf) { fprintf(mf, "%s %08x %d %s %d %d\n", j->name, j->crc, g_scale, j->pix ? g_pix_names[j->pix] : model_engine, j->w, j->h); fclose(mf); }
        }
        free(full);
    }
    for (int i = 0; i < g_nwj; i++) {
        if (widen_one(out, &g_wj[i], model_engine, mp)) failed++;
        g_done_mp += g_wj[i].mp;
        tick(0);
    }
    nj += g_nwj;
    progress(1, "done: %d pictures in %.0f s, %d failed", nj - failed, now() - g_t0, failed);
    return failed ? 1 : 0;
}

// leave without running the libraries' exit-time teardown: ncnn's Vulkan instance destructor crashes at process exit
// on some drivers (0xC0000005 after a complete build, NVIDIA RTX 5060) — everything is written and closed by then
static int finish(int rc) {
    fflush(NULL);
#ifdef _WIN32
    TerminateProcess(GetCurrentProcess(), (UINT)rc);
#endif
    _exit(rc);
}

int main(int argc, char **argv) {
    if (argc < 2) die("usage: rml-hd probe|build [options] (see the top of rml_hd.c)");
    const char *mode = argv[1], *out = NULL;
    int list = 0, cpu = 0;
    for (int i = 2; i < argc; i++) {
        const char *a = argv[i], *v = i + 1 < argc ? argv[i + 1] : NULL;
#define OPT(s) (!strcmp(a, s) && v && ++i)
        if (OPT("--game")) g_game = v;
        else if (OPT("--out")) out = v;
        else if (OPT("--bin")) g_bindir = v;
        else if (OPT("--models")) g_models = v;
        else if (OPT("--model")) g_model = v;
        else if (OPT("--scale")) g_scale = atoi(v);
        else if (OPT("--include")) { if (g_ninc < MAXINC) g_inc[g_ninc++] = v; }
        else if (OPT("--exclude")) { if (g_nexc < MAXINC) g_exc[g_nexc++] = v; }
        else if (OPT("--progress")) g_progress = v;
        else if (OPT("--pixel")) {
            if (!strcmp(v, "sharp")) g_pixel = PIX_SHARP;
            else if (!strcmp(v, "mmpx")) g_pixel = PIX_MMPX;
            else if (!strcmp(v, "off")) g_pixel = PIX_NONE;
            else die("--pixel sharp|mmpx|off");
        }
        else if (OPT("--pixel-include")) { if (g_npinc < MAXINC) g_pinc[g_npinc++] = v; }
        else if (!strcmp(a, "--prune")) g_prune = 1;
        else if (OPT("--widen")) g_widen = v;
        else if (!strcmp(a, "--cpu")) cpu = 1;                    // no GPU even if there is one
        else if (!strcmp(a, "--cpu-ai")) g_ai_cpu = 1;            // without a GPU: the model on the CPU (slow)
        else if (!strcmp(a, "--classic")) { cpu = 1; g_ai_cpu = 0; }
        else if (!strcmp(a, "--list")) list = 1;
        else die("unknown option %s", a);
    }
    if (g_scale < 2 || g_scale > 4) die("--scale 2..4");
    if (g_pixel && !g_npinc) die("--pixel needs --pixel-include PREFIX (the pictures it is for, e.g. bmp/chr/)");
    if (!strcmp(mode, "probe")) {
        if (!g_models) die("--models DIR is needed");
        double spm = engine_start(cpu, 1);
        for (int i = 0; i < g_ngpu; i++) printf("# vulkan %d: %s (type %d)\n", i, g_gpus[i].name, g_gpus[i].type);
        if (spm <= 0) { printf("none\n"); return finish(1); }
        return finish(0);
    }
    if (!strcmp(mode, "build")) {
        if (!g_game || !out) die("build needs --game and --out");
        return finish(build(out, list, cpu));
    }
    die("unknown mode %s", mode);
    return 2;
}
