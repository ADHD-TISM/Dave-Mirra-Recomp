/* Software implementation of the PS1 GPU (GP0/GP1) rendering into VRAM. */
/* worker threads; these headers go before hw.h, whose R macro clashes with them */
#if defined(_WIN32) && !defined(DM_PTHREAD)   /* DM_PTHREAD: use the POSIX threads on Windows too (a test aid) */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#else
#include <pthread.h>
#include <semaphore.h>
#include <errno.h>
#include <unistd.h>
#endif
#include <stdlib.h>
#include "hw.h"
#include "gfx.h"
#include "near_clip.h"
#include "game.h"   /* GAME_VERTEX_Y_* (near clipping) */
#include <math.h>

u16 vram[512 * 1024];
#define VR(x, y) vram[(((y) & 511) << 10) | ((x) & 1023)]

/* Internal resolution. vram always holds the console-exact picture and is what
   textures, palettes and read-backs use. With a scale above 1, hv is a second
   copy at that multiple: polygons are rasterised into it again at the higher
   resolution, everything else is written as blocks, and the display shows it. */
int g_gpu_scale = 1;          /* the setting: 1, 2, 4 or 8, or 0 = match the window (g_gpu_match) */
int g_gpu_match = 1;          /* with g_gpu_scale 0: the scale the window asks for (host_common.c present sets it) */
PicScale g_gpu_fit;           /* with g_gpu_scale 0 and the picture on the graphics card: the exact size the window asks for; xn 0 = none (use g_gpu_match) */
int g_gpu_fit_failed;         /* the exact size could not be made: not asked for again until the window or the setting changes */
int g_gpu_gl;                 /* 1 = at 2x / 4x, let the graphics card draw the picture (gpu_gl.c; early prototype) */
static int glmode;            /* it is doing so now: hv is not used, the picture is a texture */
static u16 *hv; static int hv_scale;
static PicScale hv_pic;       /* glmode: the picture's scale; hv_scale is then its whole part down */
#define HS hv_scale
#define HV(x, y) hv[(size_t)((y) & (512 * HS - 1)) * (size_t)(1024 * HS) + (size_t)((x) & (1024 * HS - 1))]
static void hi_flush(void);
static void gl_mask_sync(void);
const u16 *gpu_hires(int *scale) { hi_flush(); *scale = HS; return HS > 1 ? hv : NULL; }
/* the scale when the graphics card holds the picture, else 0 (everything queued is drawn first) */
int gpu_gl_scale(PicScale *p) { if (!glmode) return 0; hi_flush(); *p = hv_pic; return HS; }
int gpu_fitted(void) { return glmode && !pic_is_whole(hv_pic); }
/* apply g_gpu_scale; the high-resolution copy starts as the console picture enlarged */
int gpu_scale_now(void) { return hv_scale; }   /* 0 before gpu_init */
void gpu_set_scale(void) {
    int s = g_gpu_scale ? g_gpu_scale : g_gpu_match;
    if (s != 2 && s != 4 && s != 8) s = 1;
    int fit = !g_gpu_scale && g_gpu_gl && g_gpu_fit.xn > 0;   /* only the graphics card draws at a scale that is not 2, 4 or 8 */
    PicScale want = fit ? g_gpu_fit : pic_whole(s);
    if (glmode ? pic_same(want, hv_pic) : !fit && s == hv_scale) return;
    hi_flush();
    free(hv); hv = NULL; hv_scale = 1; glmode = 0;
    g_gte_prec_live = 0;   /* gte.c keeps fractions only while a picture above 1x is drawn */
    if (s == 1 && !fit) return;
    g_gte_prec_live = g_vertex_precision;   /* taken back below if the picture cannot be made */
    int on_card = g_gpu_gl && gfx->r_init(want);
    if (!on_card && fit) {   /* no memory for that size, or no renderer: the nearest whole scale, as without the exact fit */
        fprintf(stderr, "[scale] the graphics card cannot draw the picture at the window's own size; using %dx\n", s);
        g_gpu_fit.xn = 0; g_gpu_fit_failed = 1;
        want = pic_whole(s);
        if (s == 1) { g_gte_prec_live = 0; return; }
        on_card = gfx->r_init(want);
    }
    if (on_card) {   /* the picture starts as the console picture enlarged: one copy of all of vram */
        GPrim b; memset(&b, 0, sizeof b);
        b.kind = GK_BLIT; b.w = 1024; b.h = 512;
        glmode = 1; hv_pic = want; hv_scale = want.yn / want.yd > 1 ? want.yn / want.yd : 1;
        gl_mask_sync();   /* glg_init has marked all of vram changed, so a stencil rebuild here reads it all */
        gfx->r_submit(&b);
        gfx->r_flush();   /* before anything queued later, which the CPU has already drawn into vram */
        return;
    }
    hv = malloc((size_t)1024 * s * 512 * s * sizeof *hv);
    if (!hv) {   /* 8x is 64 MB: the console picture is shown instead, and the log says so */
        fprintf(stderr, "[scale] not enough memory for the %dx picture; drawing at 1x\n", s);
        g_gte_prec_live = 0;
        return;
    }
    hv_scale = s;
    for (int y = 0; y < 512 * s; y++) for (int x = 0; x < 1024 * s; x++) HV(x, y) = VR(x / s, y / s);
}

static struct {
    u32 texpage;              /* E1 bits */
    u32 tw_mask_x, tw_mask_y, tw_off_x, tw_off_y;
    s32 dx1, dy1, dx2, dy2;   /* drawing area, inclusive */
    s32 ox, oy;               /* drawing offset */
    int set_mask, check_mask;
    u32 disp_x, disp_y, hr1, hr2, vr1, vr2, dmode;
    int disp_off, dma_dir;
    u32 gpuread;
} g;

static u32 frame_field;   /* toggles every vblank (interlace field) */
/* command FIFO */
static u32 fifo[64]; static int fifo_n, fifo_need;
static int poly_line;      /* polyline in progress */
static void gl_mask_sync(void) { gfx->r_mask(g.set_mask, g.check_mask); }
/* vram transfer state */
static struct { int active, x, y, w, h, cx, cy; } xfer_in, xfer_out;

void gpu_init(void) {
    memset(&g, 0, sizeof g);
    g.disp_off = 1; g.dx2 = 1023; g.dy2 = 511;
    if (!hv_scale) hv_scale = 1;
    gpu_set_scale();
    g.hr1 = 0x200; g.hr2 = 0x200 + 2560; g.vr1 = 0x10; g.vr2 = 0x10 + 240;
}

/* ----------------------------------------------------------- pixels --- */
static const s8 dither[4][4] = { { -4, 0, -3, 1 }, { 2, -2, 3, -1 }, { -3, 1, -4, 0 }, { 3, -1, 2, -2 } };

static inline u16 blend(u16 b, u16 f, int mode) {
    int br = b & 31, bg = (b >> 5) & 31, bb = (b >> 10) & 31;
    int fr = f & 31, fg = (f >> 5) & 31, fb = (f >> 10) & 31, r, gg, bl;
    switch (mode) {
    case 0: r = (br + fr) >> 1; gg = (bg + fg) >> 1; bl = (bb + fb) >> 1; break;
    case 1: r = br + fr; gg = bg + fg; bl = bb + fb; break;
    case 2: r = br - fr; gg = bg - fg; bl = bb - fb; break;
    default: r = br + (fr >> 2); gg = bg + (fg >> 2); bl = bb + (fb >> 2); break;
    }
    if (r > 31) r = 31; if (r < 0) r = 0;
    if (gg > 31) gg = 31; if (gg < 0) gg = 0;
    if (bl > 31) bl = 31; if (bl < 0) bl = 0;
    return (u16)(r | (gg << 5) | (bl << 10));
}

/* the part of the GPU state a primitive depends on while it is being drawn */
typedef struct { s32 dx1, dy1, dx2, dy2; u32 tw_mask_x, tw_mask_y, tw_off_x, tw_off_y; int dither, set_mask, check_mask; } DS;
static inline DS ds_now(void) {
    DS s = { g.dx1, g.dy1, g.dx2, g.dy2, g.tw_mask_x, g.tw_mask_y, g.tw_off_x, g.tw_off_y,
             (int)((g.texpage >> 9) & 1), g.set_mask, g.check_mask };
    return s;
}
typedef struct { int tx, ty, depth, cx, cy; } TexInfo;
typedef struct { int x, y, r, g, b, u, v; int fx, fy; } Vtx;   /* fx, fy: eighths of a pixel to add in the 2x to 8x picture (widescreen flat polygons,
                                                                  vertex precision); 0 to 7, nothing at 1x */

static inline void put(const DS *s, u16 *d, u16 c, int semi, int mode) {
    if (s->check_mask && (*d & 0x8000)) return;
    if (semi) c = (u16)((c & 0x8000) | blend(*d, c, mode));
    *d = c | (s->set_mask ? 0x8000 : 0);
}

/* Drawing is queued and done by worker threads, each owning interleaved bands of rows, so commands keep their
   order within a row. Triangles and rectangles are queued for the console picture (vram, layer 1) as well as for
   the high-resolution copy (layer 2); a worker draws its rows of both. A primitive reads vram for its texture and
   palette, and those may be rows another worker draws: the queue keeps which blocks of vram its commands write and
   read (hz_w, hz_r) and is drained before a new command would read a block a queued one writes, or write one a
   queued one reads. So every pixel comes out as it would drawn one command at a time on one thread.
   The queue is also drained before anything else reads vram or the copy, or writes them directly. */
enum { C_TRI, C_PIX, C_FILL, C_RECT };
enum { L_VRAM = 1, L_HIRES = 2 };
typedef struct {
    u8 type, textured, raw, semi, gouraud, semimode, big, layers, flipx, flipy; u16 col;
    int x, y, w, h;   /* C_RECT: the corner, the size; v[0] holds its colour and the texture place of the corner */
    Vtx v[3]; TexInfo ti; DS ds;
} Cmd;
#define QCAP 60000
#define BAND_SHIFT 4
#define MAX_WORKERS 8
static Cmd *q; static int qn;
static int n_workers;
/* vram blocks of 64 x 16 pixels (16 across, 32 down) that the queued commands write and read in layer 1 */
static u16 hz_w[32], hz_r[32];
static int q_vram;   /* queued commands that draw into vram (layer 1) */
static void hi_run(int id, int n);
/* each worker waits for its start signal, draws its bands, and signals done */
#if defined(_WIN32) && !defined(DM_PTHREAD)
static HANDLE w_start[MAX_WORKERS], w_done[MAX_WORKERS];
static DWORD WINAPI worker_main(LPVOID arg) {
    int id = (int)(INT_PTR)arg;
    for (;;) { WaitForSingleObject(w_start[id], INFINITE); hi_run(id, n_workers); SetEvent(w_done[id]); }
    return 0;
}
static int cpu_count(void) { SYSTEM_INFO si; GetSystemInfo(&si); return (int)si.dwNumberOfProcessors; }
static int worker_start(int i) {   /* 0: this worker could not be set up (nothing of it is left) */
    w_start[i] = CreateEventA(NULL, FALSE, FALSE, NULL); w_done[i] = CreateEventA(NULL, FALSE, FALSE, NULL);
    HANDLE t = w_start[i] && w_done[i] ? CreateThread(NULL, 0, worker_main, (LPVOID)(INT_PTR)i, 0, NULL) : NULL;
    if (t) { CloseHandle(t); return 1; }
    if (w_start[i]) CloseHandle(w_start[i]);
    if (w_done[i]) CloseHandle(w_done[i]);
    w_start[i] = w_done[i] = NULL;
    return 0;
}
static void workers_run(void) {
    for (int i = 0; i < n_workers; i++) SetEvent(w_start[i]);
    WaitForMultipleObjects((DWORD)n_workers, w_done, TRUE, INFINITE);
}
#else
static sem_t w_start[MAX_WORKERS], w_done[MAX_WORKERS];
/* Again after a signal interrupts the wait; any other failure would spin for ever. The game thread reports it
   as a fatal error. A drawing thread must not open message boxes or shut SDL down (that belongs to the game
   thread, which is waiting for it), so it says so on stderr and ends the process. */
static void sem_take(sem_t *s, int worker) {
    while (sem_wait(s) != 0) {
        if (errno == EINTR) continue;
        if (!worker) host_fatal("A drawing thread could not wait (error %d).", errno);
        fprintf(stderr, "FATAL: a drawing thread could not wait (error %d)\n", errno);
        _exit(1);
    }
}
static void *worker_main(void *arg) {
    int id = (int)(intptr_t)arg;
    for (;;) { sem_take(&w_start[id], 1); hi_run(id, n_workers); sem_post(&w_done[id]); }
    return NULL;
}
static int cpu_count(void) {
#ifdef _SC_NPROCESSORS_ONLN
    long n = sysconf(_SC_NPROCESSORS_ONLN); return n > 0 ? (int)n : 1;
#else
    return 4;
#endif
}
static int worker_start(int i) {   /* 0: this worker could not be set up (nothing of it is left) */
    pthread_t t;
    if (sem_init(&w_start[i], 0, 0) != 0) return 0;
    if (sem_init(&w_done[i], 0, 0) != 0) { sem_destroy(&w_start[i]); return 0; }
    if (pthread_create(&t, NULL, worker_main, (void *)(intptr_t)i) != 0) { sem_destroy(&w_start[i]); sem_destroy(&w_done[i]); return 0; }
    pthread_detach(t);
    return 1;
}
static void workers_run(void) {
    for (int i = 0; i < n_workers; i++) sem_post(&w_start[i]);
    for (int i = 0; i < n_workers; i++) sem_take(&w_done[i], 0);
}
#endif
static void hi_flush(void) {
    if (glmode) { gfx->r_flush(); return; }
    if (!qn) return;
    if (!n_workers) {
        int n = cpu_count() - 1;
        if (n < 1) n = 1; if (n > MAX_WORKERS) n = MAX_WORKERS;
        int ok = 0, most = n;   /* ok: the workers that started; the bands are split among those only */
        /* a test hook (a list, read once, here): DMRECOMP_GFX_TEST has "workersN": only the first N threads start,
           as if the next one could not be set up (workers0: the game thread draws it all) */
        for (const char *p = getenv("DMRECOMP_GFX_TEST"); p && *p; ) {   /* whole entries only; a bad one is skipped */
            const char *e = strchr(p, ','); if (!e) e = p + strlen(p);
            if (e - p > 7 && !strncmp(p, "workers", 7)) {
                const char *d = p + 7; int v = 0;
                while (d < e && *d >= '0' && *d <= '9') { if (v < n) v = v * 10 + (*d - '0'); d++; }   /* capped: v < n before each step */
                if (d == e) most = v;
            }
            p = *e ? e + 1 : e;
        }
        while (ok < n && ok < most && worker_start(ok)) ok++;
        if (ok < n) fprintf(stderr, "[gpu] %d of %d drawing threads could be started%s%s\n", ok, n,
                            ok ? "" : "; the game thread draws everything itself", ok >= most ? " (DMRECOMP_GFX_TEST)" : "");
        n_workers = ok ? ok : -1;   /* -1: none, drawn here */
    }
    if (n_workers < 0) hi_run(0, 1);
    else workers_run();
    qn = 0; q_vram = 0;
    memset(hz_w, 0, sizeof hz_w); memset(hz_r, 0, sizeof hz_r);
}
/* the blocks of a box of vram, inclusive, inside 0..1023 x 0..511 */
static void hz_box(u16 *m, int x0, int y0, int x1, int y1) {
    if (x0 < 0) x0 = 0; if (y0 < 0) y0 = 0; if (x1 > 1023) x1 = 1023; if (y1 > 511) y1 = 511;
    if (x0 > x1 || y0 > y1) return;
    u16 bits = (u16)(((1u << ((x1 >> 6) + 1)) - 1) & ~((1u << (x0 >> 6)) - 1));
    for (int r = y0 >> 4; r <= y1 >> 4; r++) m[r] |= bits;
}
static void hz_run(u16 *m, int x, int n, int y0, int y1) {   /* n pixels from x across, wrapping at the right edge as vram does */
    x &= 1023;
    if (x + n <= 1024) hz_box(m, x, y0, x + n - 1, y1);
    else { hz_box(m, x, y0, 1023, y1); hz_box(m, 0, y0, x + n - 1025, y1); }
}
/* what a textured primitive can read: its whole texture page and its palette */
static void hz_tex(u16 *m, const TexInfo *t) {
    hz_run(m, t->tx, t->depth == 0 ? 64 : t->depth == 1 ? 128 : 256, t->ty, t->ty + 255);
    if (t->depth < 2) hz_run(m, t->cx, t->depth == 0 ? 16 : 256, t->cy, t->cy);
}
static int hz_meet(const u16 *a, const u16 *b) { for (int i = 0; i < 32; i++) if (a[i] & b[i]) return 1; return 0; }
/* before a command that writes w and reads r in layer 1 is queued: 0 when it reads what it writes itself (the caller
   then draws it one pixel after another, as the console does), else 1 once the queue holds nothing it must wait for */
static int hz_take(const u16 *w, const u16 *r) {
    if (qn == QCAP) hi_flush();   /* now, not in hi_cmd after the blocks below are noted (a flush forgets them) */
    if (hz_meet(w, r)) { hi_flush(); return 0; }
    if (hz_meet(r, hz_w) || hz_meet(w, hz_r)) hi_flush();
    for (int i = 0; i < 32; i++) { hz_w[i] |= w[i]; hz_r[i] |= r[i]; }
    return 1;
}
static Cmd *hi_cmd(int type) {
    if (!q && !(q = malloc(sizeof *q * QCAP))) host_fatal("Not enough memory for the drawing queue.");
    if (qn == QCAP) hi_flush();
    Cmd *c = &q[qn++]; c->type = (u8)type; c->ds = ds_now(); c->layers = L_HIRES;
    return c;
}

/* one console pixel, and its block in the high-resolution copy */
static inline void plot1(int x, int y, u16 c, int semi, int mode) {   /* the console picture only */
    DS s = ds_now();
    put(&s, &VR(x, y), c, semi, mode);
}
static void gl_pix(int x, int y, u16 c, int semi, int mode) {
    GPrim p; memset(&p, 0, sizeof p);
    p.kind = GK_PIX; p.x = x; p.y = y; p.w = p.h = 1; p.col = c; p.semi = semi; p.semimode = mode;
    gfx->r_dirty(y, y); gfx->r_submit(&p);
}
static inline void plot(int x, int y, u16 c, int semi, int mode) {
    DS s = ds_now();
    put(&s, &VR(x, y), c, semi, mode);
    if (glmode) gl_pix(x, y, c, semi, mode);
    else if (HS > 1) { Cmd *k = hi_cmd(C_PIX); k->x = x; k->y = y; k->col = c; k->semi = (u8)semi; k->semimode = (u8)mode; }
}

static inline u16 texel(const DS *s, const TexInfo *t, int u, int v) {
    u &= 0xff; v &= 0xff;
    u = (u & ~(s->tw_mask_x * 8)) | ((s->tw_off_x & s->tw_mask_x) * 8);
    v = (v & ~(s->tw_mask_y * 8)) | ((s->tw_off_y & s->tw_mask_y) * 8);
    switch (t->depth) {
    case 0: { u16 w = VR(t->tx + (u >> 2), t->ty + v); return VR(t->cx + ((w >> ((u & 3) * 4)) & 0xf), t->cy); }
    case 1: { u16 w = VR(t->tx + (u >> 1), t->ty + v); return VR(t->cx + ((w >> ((u & 1) * 8)) & 0xff), t->cy); }
    default: return VR(t->tx + u, t->ty + v);
    }
}

/* the texture window as two masks per axis, made once per triangle: texel_w(w, t, u, v) == texel(ds, t, u, v) */
typedef struct { u32 um, uo, vm, vo; } TexWin;
static inline TexWin texwin(const DS *s) {
    TexWin w = { ~(s->tw_mask_x * 8), (s->tw_off_x & s->tw_mask_x) * 8, ~(s->tw_mask_y * 8), (s->tw_off_y & s->tw_mask_y) * 8 };
    return w;
}
static inline u16 texel_w(const TexWin *w, const TexInfo *t, int u, int v) {
    u = (int)(((u32)(u & 0xff) & w->um) | w->uo);
    v = (int)(((u32)(v & 0xff) & w->vm) | w->vo);
    switch (t->depth) {
    case 0: { u16 x = VR(t->tx + (u >> 2), t->ty + v); return VR(t->cx + ((x >> ((u & 3) * 4)) & 0xf), t->cy); }
    case 1: { u16 x = VR(t->tx + (u >> 1), t->ty + v); return VR(t->cx + ((x >> ((u & 1) * 8)) & 0xff), t->cy); }
    default: return VR(t->tx + u, t->ty + v);
    }
}

static inline u16 shade(int r, int gg, int b, int x, int y, int dith) {
    if (dith) { int d = dither[y & 3][x & 3]; r += d; gg += d; b += d; }
    if (r < 0) r = 0; if (r > 255) r = 255;
    if (gg < 0) gg = 0; if (gg > 255) gg = 255;
    if (b < 0) b = 0; if (b > 255) b = 255;
    return (u16)((r >> 3) | ((gg >> 3) << 5) | ((b >> 3) << 10));
}

static inline u16 modulate(u16 t, int r, int gg, int b, int x, int y, int dith) {
    int tr = (t & 31) << 3, tg = ((t >> 5) & 31) << 3, tb = ((t >> 10) & 31) << 3;
    return shade((tr * r) >> 7, (tg * gg) >> 7, (tb * b) >> 7, x, y, dith) | (t & 0x8000);
}

/* -------------------------------------------------------- triangles --- */
/* S = 1 draws into vram. S = HS draws into the high-resolution copy, and only
   the rows of band `id` out of `nb`. */
static void tri(const DS *ds, const Vtx *a0, const Vtx *a1, const Vtx *a2, int textured, int raw, int semi,
                int gouraud, const TexInfo *ti, int semimode, int S, int id, int nb, int big) {
    Vtx s0 = *a0, s1 = *a1, s2 = *a2;
    const Vtx *v0 = &s0, *v1 = &s1, *v2 = &s2;
    /* reject oversized primitives like the hardware does; big = a piece of a polygon cut near the camera (near_clip.h),
       which the hardware never saw */
    int minx = v0->x, maxx = v0->x, miny = v0->y, maxy = v0->y;
    const Vtx *vv[3] = { v0, v1, v2 };
    for (int i = 1; i < 3; i++) {
        if (vv[i]->x < minx) minx = vv[i]->x; if (vv[i]->x > maxx) maxx = vv[i]->x;
        if (vv[i]->y < miny) miny = vv[i]->y; if (vv[i]->y > maxy) maxy = vv[i]->y;
    }
    if (!big && (maxx - minx >= 1024 || maxy - miny >= 512)) return;
    s0.x = s0.x * S + s0.fx * S / 8; s1.x = s1.x * S + s1.fx * S / 8; s2.x = s2.x * S + s2.fx * S / 8;   /* fx, fy are 0 to 7: nothing at S = 1 */
    s0.y = s0.y * S + s0.fy * S / 8; s1.y = s1.y * S + s1.fy * S / 8; s2.y = s2.y * S + s2.fy * S / 8;
    minx *= S; maxx = maxx * S + (S - 1); miny *= S; maxy = maxy * S + (S - 1);   /* + S - 1: a corner's fraction can put it there */
    s64 area = (s64)(v1->x - v0->x) * (v2->y - v0->y) - (s64)(v2->x - v0->x) * (v1->y - v0->y);
    if (area == 0) return;
    if (area < 0) { const Vtx *t = v1; v1 = v2; v2 = t; area = -area; }
    if (minx < ds->dx1 * S) minx = ds->dx1 * S; if (maxx > (ds->dx2 + 1) * S - 1) maxx = (ds->dx2 + 1) * S - 1;
    if (miny < ds->dy1 * S) miny = ds->dy1 * S; if (maxy > (ds->dy2 + 1) * S - 1) maxy = (ds->dy2 + 1) * S - 1;
    if (minx > maxx || miny > maxy) return;
    int dith = ds->dither;
    if (!gouraud && (!textured || raw)) dith = 0;
    const TexWin tw = texwin(ds);

    /* edge setup: e_i(x,y) = A*x + B*y + C, top-left rule bias */
    const Vtx *P[3] = { v0, v1, v2 };
    s64 A[3], B[3], C[3]; int bias[3];
    for (int i = 0; i < 3; i++) {
        const Vtx *a = P[(i + 1) % 3], *b = P[(i + 2) % 3];
        A[i] = a->y - b->y; B[i] = b->x - a->x;
        C[i] = (s64)a->x * b->y - (s64)a->y * b->x;
        int top_left = (A[i] > 0) || (A[i] == 0 && B[i] < 0);
        bias[i] = top_left ? 0 : -1;
    }
    double inv = 1.0 / (double)area;
    for (int y = miny; y <= maxy; y++) {
        if (nb > 1) {   /* not this worker's band: on to the first row of its next one (each row is set up afresh) */
            int band = y >> BAND_SHIFT, mine = band - band % nb + id;
            if (mine != band) {
                if (mine < band) mine += nb;
                y = (mine << BAND_SHIFT) - 1;
                continue;
            }
        }
        /* the pixels of this row inside all three edges form one span [xa, xb] */
        s64 e[3]; int xa = minx, xb = maxx, empty = 0;
        for (int i = 0; i < 3; i++) {
            e[i] = A[i] * minx + B[i] * y + C[i];
            s64 t = e[i] + bias[i];                       /* inside when t + A*k >= 0 */
            if (A[i] > 0) {
                if (t < 0) { s64 k = (-t + A[i] - 1) / A[i]; if (k > maxx - minx) empty = 1; else if (minx + (int)k > xa) xa = minx + (int)k; }
            } else if (A[i] < 0) {
                if (t < 0) empty = 1;
                else { s64 k = t / -A[i]; if (k < maxx - minx && minx + (int)k < xb) xb = minx + (int)k; }
            } else if (t < 0) empty = 1;
        }
        if (empty || xa > xb) continue;
        s64 e0 = e[0] + A[0] * (xa - minx), e1 = e[1] + A[1] * (xa - minx), e2 = e[2] + A[2] * (xa - minx);
        u16 *row = S == 1 ? &vram[(y & 511) << 10] : hv + (size_t)(y & (512 * S - 1)) * (size_t)(1024 * S);
        int xmask = 1024 * S - 1;
        if (S > 1) {
            /* high-resolution copy: every colour and texture coordinate is linear in x, so step them
               across the span instead of rebuilding them from the three edge values at each pixel
               (this copy is drawn 4 or 16 times as many pixels as the console picture) */
            double cr = (e0 * v0->r + e1 * v1->r + e2 * v2->r) * inv, sr = (A[0] * v0->r + A[1] * v1->r + A[2] * v2->r) * inv;
            double cg = (e0 * v0->g + e1 * v1->g + e2 * v2->g) * inv, sg = (A[0] * v0->g + A[1] * v1->g + A[2] * v2->g) * inv;
            double cb = (e0 * v0->b + e1 * v1->b + e2 * v2->b) * inv, sb = (A[0] * v0->b + A[1] * v1->b + A[2] * v2->b) * inv;
            double cu = (e0 * v0->u + e1 * v1->u + e2 * v2->u) * inv, su = (A[0] * v0->u + A[1] * v1->u + A[2] * v2->u) * inv;
            double cv = (e0 * v0->v + e1 * v1->v + e2 * v2->v) * inv, sv = (A[0] * v0->v + A[1] * v1->v + A[2] * v2->v) * inv;
            /* what does not change along the span is worked out once: a flat colour (its rounding gives the vertex's
               own value), and nothing of the colour for a raw texture, which does not use it */
            int r = v0->r, gg = v0->g, b = v0->b;
            if (textured) {
                /* At 2x and 4x a texel covers several pixels of a row: the texel, and for a flat colour without
                   dithering the colour made from it, are worked out again only when the texture place changes.
                   vram does not change under this span (the queue's blocks, hz_take), so the result is the same. */
                int lu = 0, lv = 0, have = 0, lc_ok = 0; u16 t = 0, lc = 0;
                const int same_c = !raw && !gouraud && !dith;
                for (int x = xa; x <= xb; x++, cr += sr, cg += sg, cb += sb, cu += su, cv += sv) {
                    int iu = (int)cu, iv = (int)cv;
                    if (!have || iu != lu || iv != lv) { t = texel_w(&tw, ti, iu, iv); lu = iu; lv = iv; have = 1; lc_ok = 0; }
                    if (!t) continue;
                    u16 c = t;
                    if (same_c) {
                        if (!lc_ok) { lc = modulate(t, r, gg, b, x, y, 0); lc_ok = 1; }
                        c = lc;
                    } else if (!raw) {
                        if (gouraud) { r = (int)(cr + 0.5); gg = (int)(cg + 0.5); b = (int)(cb + 0.5); }
                        c = modulate(t, r, gg, b, x, y, dith);
                    }
                    put(ds, &row[x & xmask], c, semi && (t & 0x8000), semimode);
                }
            } else if (gouraud) {
                for (int x = xa; x <= xb; x++, cr += sr, cg += sg, cb += sb)
                    put(ds, &row[x & xmask], shade((int)(cr + 0.5), (int)(cg + 0.5), (int)(cb + 0.5), x, y, dith), semi, semimode);
            } else {
                for (int x = xa; x <= xb; x++)
                    put(ds, &row[x & xmask], shade(r, gg, b, x, y, dith), semi, semimode);
            }
            continue;
        }
        for (int x = xa; x <= xb; x++, e0 += A[0], e1 += A[1], e2 += A[2]) {
            double w0 = e0 * inv, w1 = e1 * inv, w2 = e2 * inv;
            int r = v0->r, gg = v0->g, b = v0->b;
            if (gouraud) {
                r = (int)(w0 * v0->r + w1 * v1->r + w2 * v2->r + 0.5);
                gg = (int)(w0 * v0->g + w1 * v1->g + w2 * v2->g + 0.5);
                b = (int)(w0 * v0->b + w1 * v1->b + w2 * v2->b + 0.5);
            }
            if (textured) {
                int u = (int)(w0 * v0->u + w1 * v1->u + w2 * v2->u);
                int v = (int)(w0 * v0->v + w1 * v1->v + w2 * v2->v);
                u16 t = texel_w(&tw, ti, u, v);
                if (!t) continue;
                u16 c = raw ? t : modulate(t, r, gg, b, x, y, dith);
                put(ds, &row[x & xmask], c, semi && (t & 0x8000), semimode);
            } else {
                put(ds, &row[x & xmask], shade(r, gg, b, x, y, dith), semi, semimode);
            }
        }
    }
}

/* a rectangle (cmd_rect) into layer 1 (S = 1) or the high-resolution copy (S = HS, each console pixel a block of S x S),
   only the rows of band `id` out of `n`. Every pixel's colour comes from the console picture, as cmd_rect drew it. */
static void rect_run(const Cmd *c, int S, int id, int n) {
    const DS *ds = &c->ds;
    int r = c->v[0].r, gg = c->v[0].g, b = c->v[0].b;
    u16 flat = shade(r, gg, b, 0, 0, 0);
    for (int yy = 0; yy < c->h; yy++) {
        int y = c->y + yy; if (y < ds->dy1 || y > ds->dy2) continue;
        int mine = 0;   /* this worker owns one of the rows this console row becomes */
        for (int j = 0; j < S && !mine; j++) mine = n <= 1 || (((y * S + j) >> BAND_SHIFT) % n) == id;
        if (!mine) continue;
        for (int xx = 0; xx < c->w; xx++) {
            int x = c->x + xx; if (x < ds->dx1 || x > ds->dx2) continue;
            u16 col = flat; int semi = c->semi;
            if (c->textured) {
                int u = c->v[0].u + (c->flipx ? -xx : xx), v = c->v[0].v + (c->flipy ? -yy : yy);
                u16 t = texel(ds, &c->ti, u, v);
                if (!t) continue;
                col = c->raw ? t : modulate(t, r, gg, b, x, y, 0);
                semi = c->semi && (t & 0x8000);
            }
            if (S == 1) { put(ds, &VR(x, y), col, semi, c->semimode); continue; }
            for (int j = 0; j < S; j++) {
                int Y = y * S + j;
                if (n > 1 && ((Y >> BAND_SHIFT) % n) != id) continue;
                for (int i = 0; i < S; i++) put(ds, &HV(x * S + i, Y), col, semi, c->semimode);
            }
        }
    }
}

/* draw the queued commands into the rows of band `id` out of `n` */
static void hi_run(int id, int n) {
    int S = HS;
    for (int k = 0; k < qn; k++) {
        const Cmd *c = &q[k];
        if (c->type == C_TRI) {
            if (c->layers & L_VRAM)
                tri(&c->ds, &c->v[0], &c->v[1], &c->v[2], c->textured, c->raw, c->semi, c->gouraud, &c->ti, c->semimode, 1, id, n, c->big);
            if ((c->layers & L_HIRES) && S > 1)
                tri(&c->ds, &c->v[0], &c->v[1], &c->v[2], c->textured, c->raw, c->semi, c->gouraud, &c->ti, c->semimode, S, id, n, c->big);
        } else if (c->type == C_RECT) {
            if (c->layers & L_VRAM) rect_run(c, 1, id, n);
            if ((c->layers & L_HIRES) && S > 1) rect_run(c, S, id, n);
        } else if (c->type == C_PIX) {
            for (int j = 0; j < S; j++) {
                int y = c->y * S + j;
                if (((y >> BAND_SHIFT) % n) != id) continue;
                for (int i = 0; i < S; i++) put(&c->ds, &HV(c->x * S + i, y), c->col, c->semi, c->semimode);
            }
        } else {
            for (int yy = 0; yy < c->h * S; yy++) {
                int y = c->y * S + yy;
                if (((y >> BAND_SHIFT) % n) != id) continue;
                for (int xx = 0; xx < c->w * S; xx++) HV(c->x * S + xx, y) = c->col;
            }
        }
    }
}

static inline s32 sx11(u32 v) { return ((s32)(v << 21)) >> 21; }

/* one triangle: into the console picture, and into the 2x / 4x copy or to the graphics card */
static void draw3(const DS *ds, const Vtx *a, const Vtx *b, const Vtx *c3v, int textured, int raw, int semi, int gouraud,
                  const TexInfo *ti, int semimode, int big) {
    if (!glmode) {   /* queued for the workers, into vram and (at 2x / 4x) the high-resolution copy */
        int minx = a->x, maxx = a->x, miny = a->y, maxy = a->y;
        const Vtx *c3[3] = { a, b, c3v };
        for (int i = 1; i < 3; i++) {
            if (c3[i]->x < minx) minx = c3[i]->x; if (c3[i]->x > maxx) maxx = c3[i]->x;
            if (c3[i]->y < miny) miny = c3[i]->y; if (c3[i]->y > maxy) maxy = c3[i]->y;
        }
        if (!big && (maxx - minx >= 1024 || maxy - miny >= 512)) return;   /* tri drops it too */
        if (minx < ds->dx1) minx = ds->dx1; if (maxx > ds->dx2) maxx = ds->dx2;
        if (miny < ds->dy1) miny = ds->dy1; if (maxy > ds->dy2) maxy = ds->dy2;
        if (minx > maxx || miny > maxy) return;   /* nothing of it inside the drawing area, at any scale */
        u16 w[32] = { 0 }, r[32] = { 0 };
        hz_box(w, minx, miny, maxx, maxy);
        if (textured) hz_tex(r, ti);
        int layers = L_VRAM;
        if (!hz_take(w, r)) {   /* it reads vram it writes: the console picture now, one pixel after another */
            tri(ds, a, b, c3v, textured, raw, semi, gouraud, ti, semimode, 1, 0, 1, big);
            if (HS == 1) return;
            u16 none[32] = { 0 };
            hz_take(none, r);   /* the copy reads the texture as it is after this; later writes must wait for it */
            layers = 0;
        }
        if (HS > 1) layers |= L_HIRES;
        Cmd *c = hi_cmd(C_TRI);
        c->ds = *ds; c->layers = (u8)layers;
        if (layers & L_VRAM) q_vram++;
        c->v[0] = *a; c->v[1] = *b; c->v[2] = *c3v; c->ti = *ti;
        c->textured = textured != 0; c->raw = raw != 0; c->semi = semi != 0; c->gouraud = gouraud != 0; c->semimode = (u8)semimode;
        c->big = (u8)(big != 0);
        return;
    }
    tri(ds, a, b, c3v, textured, raw, semi, gouraud, ti, semimode, 1, 0, 1, big);   /* the graphics card draws the picture */
    {
        const Vtx *c3[3] = { a, b, c3v };
        int minx = c3[0]->x, maxx = minx, miny = c3[0]->y, maxy = miny;
        for (int i = 1; i < 3; i++) {
            if (c3[i]->x < minx) minx = c3[i]->x;
            if (c3[i]->x > maxx) maxx = c3[i]->x;
            if (c3[i]->y < miny) miny = c3[i]->y;
            if (c3[i]->y > maxy) maxy = c3[i]->y;
        }
        if (!big && (maxx - minx >= 1024 || maxy - miny >= 512)) return;   /* the hardware drops oversized primitives */
        GPrim p; memset(&p, 0, sizeof p);
        p.kind = GK_TRI;
        for (int i = 0; i < 3; i++) { p.vx[i] = c3[i]->x; p.vfx[i] = c3[i]->fx; p.vfy[i] = c3[i]->fy; p.vy[i] = c3[i]->y; p.vr[i] = c3[i]->r; p.vg[i] = c3[i]->g; p.vb[i] = c3[i]->b; p.vu[i] = c3[i]->u; p.vv[i] = c3[i]->v; }
        p.textured = textured != 0; p.raw = raw != 0; p.semi = semi != 0; p.semimode = semimode;
        p.dither = ds->dither && (gouraud || (textured && !raw));
        p.tx = ti->tx; p.ty = ti->ty; p.depth = ti->depth; p.cx = ti->cx; p.cy = ti->cy;
        p.tw[0] = ds->tw_mask_x; p.tw[1] = ds->tw_mask_y; p.tw[2] = ds->tw_off_x; p.tw[3] = ds->tw_off_y;
        p.clip[0] = ds->dx1; p.clip[1] = ds->dy1; p.clip[2] = ds->dx2; p.clip[3] = ds->dy2;
        if (big) { if (miny < 0) miny = 0; if (maxy > 511) maxy = 511; }
        gfx->r_dirty(miny, maxy); gfx->r_submit(&p);
    }
}

/* Widescreen near clipping (near_clip.h): one triangle of a polygon with a corner the console projected wrongly.
   It is cut where it passes NEAR_Z in front of the camera, every corner the console got wrong is projected again,
   what is left is cut to a band around the drawing area (so the numbers stay small), and drawn as a fan. Colours
   and texture places along a cut edge are taken at the same point of the edge as the cut. */
typedef struct { double x, y, z, r, g, b, u, v; int orig; } NCorner;
typedef struct { double x, y, r, g, b, u, v; } NScreen;
static int nclip_z(const NCorner *in, int n, NCorner *out) {
    int m = 0;
    for (int i = 0; i < n; i++) {
        const NCorner *a = &in[i], *b = &in[(i + 1) % n];
        int ain = a->z >= NEAR_Z, bin = b->z >= NEAR_Z;
        if (ain) out[m++] = *a;
        if (ain != bin) {
            double t = (NEAR_Z - a->z) / (b->z - a->z);
            NCorner c = { a->x + t * (b->x - a->x), a->y + t * (b->y - a->y), NEAR_Z, a->r + t * (b->r - a->r),
                          a->g + t * (b->g - a->g), a->b + t * (b->b - a->b), a->u + t * (b->u - a->u), a->v + t * (b->v - a->v), -1 };
            out[m++] = c;
        }
    }
    return m;
}
static int nclip_band(const NScreen *in, int n, NScreen *out, int axis, double lim, int keep_below) {
    int m = 0;
    for (int i = 0; i < n; i++) {
        const NScreen *a = &in[i], *b = &in[(i + 1) % n];
        double av = axis ? a->y : a->x, bv = axis ? b->y : b->x;
        int ain = keep_below ? av <= lim : av >= lim, bin = keep_below ? bv <= lim : bv >= lim;
        if (ain) out[m++] = *a;
        if (ain != bin) {
            double t = (lim - av) / (bv - av);
            NScreen c = { a->x + t * (b->x - a->x), a->y + t * (b->y - a->y), a->r + t * (b->r - a->r), a->g + t * (b->g - a->g),
                          a->b + t * (b->b - a->b), a->u + t * (b->u - a->u), a->v + t * (b->v - a->v) };
            if (axis) c.y = lim; else c.x = lim;
            out[m++] = c;
        }
    }
    return m;
}
/* one piece, already cut at NEAR_Z and projected: cut to a band 2048 pixels past each edge of vram (far more than any
   drawing area, small enough for the rasteriser) and draw it as a fan */
typedef struct { const DS *ds; const TexInfo *ti; int textured, raw, semi, gouraud, semimode, pieces; } NDraw;
static void near_piece(NDraw *d, const NScreen *sc, int n) {
    NScreen t1[12], t2[12];
    int m = nclip_band(sc, n, t1, 0, -2048, 0);
    m = nclip_band(t1, m, t2, 0, 1024 + 2048, 1);
    m = nclip_band(t2, m, t1, 1, -2048, 0);
    m = nclip_band(t1, m, t2, 1, 512 + 2048, 1);
    if (m < 3) return;
    Vtx o[12];
    for (int k = 0; k < m; k++) {
        double fx = floor(t2[k].x);
        o[k].x = (int)fx;
        if (g_gte_prec_live) {   /* vertex precision: eighths in both directions, so an exact corner lands where its neighbours put it.
                                    The rows of split points in the console picture (vram) then round down, not to nearest:
                                    these pieces are widescreen geometry the console never drew. */
            double fy = floor(t2[k].y);
            o[k].fx = (int)((t2[k].x - fx) * 8.0); if (o[k].fx > 7) o[k].fx = 7;
            o[k].y = (int)fy; o[k].fy = (int)((t2[k].y - fy) * 8.0); if (o[k].fy > 7) o[k].fy = 7;
        } else {   /* quarters across, as before (as eighths); whole rows */
            o[k].fx = (int)((t2[k].x - fx) * 4.0); if (o[k].fx > 3) o[k].fx = 3;
            o[k].fx *= 2; o[k].fy = 0;
            o[k].y = (int)floor(t2[k].y + 0.5);
        }
        o[k].r = (int)(t2[k].r + 0.5); o[k].g = (int)(t2[k].g + 0.5); o[k].b = (int)(t2[k].b + 0.5);
        o[k].u = (int)(t2[k].u + 0.5); o[k].v = (int)(t2[k].v + 0.5);
    }
    for (int k = 1; k + 1 < m; k++) draw3(d->ds, &o[0], &o[k], &o[k + 1], d->textured, d->raw, d->semi, d->gouraud, d->ti, d->semimode, 1);
}
/* The console maps textures flat across the screen, which is only right while a polygon's corners are at about the same
   distance; the games cut what comes close into small polygons for that. A cut polygon reaches from the plane in front
   of the camera to far away, so it is split here, in 3D (colours and texture places taken at the 3D midpoints, so they
   are right there), until each piece's corners are within 1.5 times each other's distance or the piece is small on
   screen. The edges stay straight on screen, so pieces of different sizes meet without gaps. */
#define NEAR_SPLIT_DEPTH 6
#define NEAR_SPLIT_PIECES 2048
static void near_split(NDraw *d, const NCorner *c, const NScreen *s, int depth) {
    double zmin = c[0].z, zmax = c[0].z, xmin = s[0].x, xmax = s[0].x, ymin = s[0].y, ymax = s[0].y;
    for (int k = 1; k < 3; k++) {
        if (c[k].z < zmin) zmin = c[k].z; if (c[k].z > zmax) zmax = c[k].z;
        if (s[k].x < xmin) xmin = s[k].x; if (s[k].x > xmax) xmax = s[k].x;
        if (s[k].y < ymin) ymin = s[k].y; if (s[k].y > ymax) ymax = s[k].y;
    }
    int small = xmax - xmin < 8 && ymax - ymin < 8;
    if (depth >= NEAR_SPLIT_DEPTH || d->pieces >= NEAR_SPLIT_PIECES || small || zmax <= zmin * 1.5) {
        d->pieces++; near_piece(d, s, 3); return;
    }
    /* the midpoints of the three edges, in 3D and on screen */
    NCorner m[3]; NScreen ms[3];
    for (int k = 0; k < 3; k++) {
        const NCorner *a = &c[k], *b = &c[(k + 1) % 3];
        NCorner t = { (a->x + b->x) / 2, (a->y + b->y) / 2, (a->z + b->z) / 2, (a->r + b->r) / 2, (a->g + b->g) / 2,
                      (a->b + b->b) / 2, (a->u + b->u) / 2, (a->v + b->v) / 2, -1 };
        m[k] = t;
        /* on screen: where the 3D midpoint lands on the straight edge between the two ends' screen places */
        double w = b->z / (a->z + b->z);   /* perspective: the 3D midpoint is nearer the nearer end on screen */
        NScreen u = { s[k].x + w * (s[(k + 1) % 3].x - s[k].x), s[k].y + w * (s[(k + 1) % 3].y - s[k].y),
                      t.r, t.g, t.b, t.u, t.v };
        ms[k] = u;
    }
    NCorner q[3]; NScreen qs[3];
#define NEAR_SUB(i0, s0, i1, s1, i2, s2) do { q[0] = i0; q[1] = i1; q[2] = i2; qs[0] = s0; qs[1] = s1; qs[2] = s2; \
                                              near_split(d, q, qs, depth + 1); } while (0)
    NEAR_SUB(c[0], s[0], m[0], ms[0], m[2], ms[2]);
    NEAR_SUB(m[0], ms[0], c[1], s[1], m[1], ms[1]);
    NEAR_SUB(m[2], ms[2], m[1], ms[1], c[2], s[2]);
    NEAR_SUB(m[0], ms[0], m[1], ms[1], m[2], ms[2]);
#undef NEAR_SUB
}
static void near_tri(const DS *ds, const Vtx *v, const NearVtx *nv, const int *idx, int textured, int raw, int semi, int gouraud,
                     const TexInfo *ti, int semimode) {
    NCorner in[3], cz[4];
    for (int k = 0; k < 3; k++) {
        const Vtx *s = &v[idx[k]]; const NearVtx *p = &nv[idx[k]];
        NCorner c = { p->x, p->y, p->z, s->r, s->g, s->b, s->u, s->v, idx[k] };
        in[k] = c;
    }
    int n = nclip_z(in, 3, cz);
    if (n < 3) return;   /* all of it behind the plane */
    NScreen sc[4];
    for (int k = 0; k < n; k++) {
        double x, y;
        if (cz[k].orig >= 0 && nv[cz[k].orig].exact) {   /* the console's own place, with its fraction (vertex precision) as its neighbours have it */
            x = v[cz[k].orig].x + v[cz[k].orig].fx / 8.0; y = v[cz[k].orig].y + v[cz[k].orig].fy / 8.0;
        }
        else {
            s64 sx16; s32 sy; const NearVtx *p = &nv[cz[k].orig >= 0 ? cz[k].orig : idx[0]];
            near_project(p, (s32)cz[k].x, (s32)cz[k].y, (s32)cz[k].z, &sx16, &sy);
            x = (double)sx16 / 65536.0 + g.ox; y = (double)sy + g.oy;
        }
        NScreen s = { x, y, cz[k].r, cz[k].g, cz[k].b, cz[k].u, cz[k].v };
        sc[k] = s;
    }
    NDraw d = { ds, ti, textured, raw, semi, gouraud, semimode, 0 };
    for (int k = 1; k + 1 < n; k++) {
        NCorner c3[3] = { cz[0], cz[k], cz[k + 1] }; NScreen s3[3] = { sc[0], sc[k], sc[k + 1] };
        near_split(&d, c3, s3, 0);
    }
}

/* Widescreen: the 3D picture is squeezed in the GTE and stretched again by the host, which would make everything flat
   that is drawn over it (the HUD, texts) or behind it (the sky) wide. While gpu_2d is set (mem.c: those parts of the list),
   polygons are squeezed here by the same factor, towards the middle of the drawing area, so they keep their shape on
   screen. One that spans nearly the whole width (a fade, a darkening) is left alone: it has to cover the picture.
   gpu_2d is 2 for the sky: its row is drawn wider than the screen (ws_sky_right in host_common.c), at very wide shapes
   past x = 1023, so its x is read as the full halfword the game wrote, not as the 11 bits the console keeps; the
   squeeze brings it back on screen. */
int gpu_2d;
int gpu_3d;   /* mem.c: the 3D part of the drawing list is being drawn (its slots before GAME_HUD_SLOT); vertex precision is used only there */
extern int g_ws_kq;
static void cmd_polygon(void) {
    u32 c = fifo[0], op = c >> 24;
    int quad = op & 8, textured = op & 4, semi = op & 2, raw = op & 1, gouraud = op & 0x10;
    int n = quad ? 4 : 3, k = 1;
    Vtx v[4]; TexInfo ti = { 0 }; int projected = 0;   /* corners that came out of the GTE (widescreen) */
    int pfx[4], pfy[4], nw[4], pn = 0;                 /* vertex precision: each corner's fraction, how many were found */
    u32 clut = 0, tpage = g.texpage;
    /* near_clip.h: with widescreen on, the corners of a 3D polygon are looked up; one the console projected wrongly
       sends the whole polygon to near_tri */
    NearVtx nv[4]; int nearon = !gpu_2d && near_clip_on(), nearfound = nearon, nearwrong = 0;
    for (int i = 0; i < n; i++) {
        u32 col = (i > 0 && gouraud) ? fifo[k++] : fifo[0];
        u32 xy = fifo[k++];
        v[i].r = col & 0xff; v[i].g = (col >> 8) & 0xff; v[i].b = (col >> 16) & 0xff;
        v[i].x = (gpu_2d == 2 ? (s32)(s16)xy : sx11(xy)) + g.ox; v[i].y = sx11(xy >> 16) + g.oy; v[i].fx = v[i].fy = 0;
        pfx[i] = pfy[i] = 0; nw[i] = 0;
        if (g_gte_prec_live && gpu_3d == 1 && gte_prec_find(xy, &pfx[i], &pfy[i]) != 0) pn++;   /* present, usable or not */
        if (nearon) {
            NearVtx p;
            if (gte_near_find(xy, &p)) {
                nv[i] = p;
                if (!p.exact) {   /* its word is 16 bits wide (gte.c): if it is drawn as it is, place it as the console
                                     would have: the GTE's clamp to +-1024, then whatever the game did to y */
                    s32 x = p.sx < -0x400 ? -0x400 : p.sx > 0x3ff ? 0x3ff : p.sx;
                    s32 y = p.sy < -0x400 ? -0x400 : p.sy > 0x3ff ? 0x3ff : p.sy;
#ifdef GAME_VERTEX_Y_ADD
                    if (p.ymode) y = (y + GAME_VERTEX_Y_ADD) >> GAME_VERTEX_Y_SHIFT;
#endif
                    v[i].x = sx11((u32)x) + g.ox; v[i].y = sx11((u32)y) + g.oy;
                    nearwrong = 1; nw[i] = 1;
                }
            } else nearfound = 0;   /* other words keep the console's 11 bits: the game relies on them wrapping */
        }
        if (gpu_2d && gte_sxy_seen(xy)) projected++;
        if (textured) {
            u32 uv = fifo[k++];
            v[i].u = uv & 0xff; v[i].v = (uv >> 8) & 0xff;
            if (i == 0) clut = uv >> 16;
            if (i == 1) tpage = uv >> 16;
        } else v[i].u = v[i].v = 0;
    }
    /* vertex precision: in the 3D slots every corner found keeps its fraction (a shared word gets the same answer in
       every polygon, so edges stay closed). The flat part (the HUD slots) keeps none, also for the models the game puts
       there: a text whose corner words all match projections would move, and a model polygon with one corner not
       projected would lose its fractions while its neighbour kept them, opening its shared edge. A corner the console
       projected wrongly (near_clip.h) keeps none. */
    if (pn)
        for (int i = 0; i < n; i++) if (!nw[i]) { v[i].fx = pfx[i]; v[i].fy = pfy[i]; }
    if (gpu_2d && projected < n) {   /* all corners projected: a 3D polygon the game put in front, squeezed already */
        int lo = v[0].x, hi = lo, wide = g.dx2 - g.dx1 + 1, mid = g.dx1 + wide / 2;
        for (int i = 1; i < n; i++) { if (v[i].x < lo) lo = v[i].x; if (v[i].x > hi) hi = v[i].x; }
        if (hi - lo < wide - wide / 8)
            for (int i = 0; i < n; i++) {   /* to a quarter of a pixel: the 2x and 4x pictures use the fraction, small text needs it */
                int q = (int)(((s64)(v[i].x - mid) * 4 * g_ws_kq + 0x8000) >> 16);
                v[i].x = mid + (q >> 2); v[i].fx = (q & 3) * 2; v[i].fy = 0;   /* quarters, as eighths */
            }
    }
    int semimode = (g.texpage >> 5) & 3;
    if (textured) {
        g.texpage = (g.texpage & ~0x9ffu) | (tpage & 0x9ff);
        semimode = (tpage >> 5) & 3;
        ti.tx = (tpage & 0xf) * 64; ti.ty = ((tpage >> 4) & 1) * 256;
        ti.depth = (tpage >> 7) & 3; if (ti.depth == 3) ti.depth = 2;
        ti.cx = (clut & 0x3f) * 16; ti.cy = (clut >> 6) & 0x1ff;
    }
    if (raw && !textured) raw = 0;
    DS ds = ds_now();
    if (nearwrong && nearfound) {   /* near_clip.h: cut it at the plane in front of the camera instead */
        static const int tris[2][3] = { { 0, 1, 2 }, { 1, 2, 3 } };
        for (int t = 0; t < (quad ? 2 : 1); t++) near_tri(&ds, v, nv, tris[t], textured, raw, semi, gouraud, &ti, semimode);
        return;
    }
    for (int t = 0; t < (quad ? 2 : 1); t++)
        draw3(&ds, &v[t], &v[t + 1], &v[t + 2], textured, raw, semi, gouraud, &ti, semimode, 0);
}

static void cmd_rect(void) {
    u32 c = fifo[0], op = c >> 24;
    int textured = op & 4, semi = op & 2, raw = op & 1, k = 1;
    u32 xy = fifo[k++], uv = textured ? fifo[k++] : 0;
    int w, h;
    switch ((op >> 3) & 3) {
    case 0: w = fifo[k] & 0x3ff; h = (fifo[k] >> 16) & 0x1ff; break;
    case 1: w = h = 1; break;
    case 2: w = h = 8; break;
    default: w = h = 16; break;
    }
    int x0 = sx11(xy) + g.ox, y0 = sx11(xy >> 16) + g.oy;
    int r = c & 0xff, gg = (c >> 8) & 0xff, b = (c >> 16) & 0xff;
    TexInfo ti;
    ti.tx = (g.texpage & 0xf) * 64; ti.ty = ((g.texpage >> 4) & 1) * 256;
    ti.depth = (g.texpage >> 7) & 3; if (ti.depth == 3) ti.depth = 2;
    ti.cx = ((uv >> 16) & 0x3f) * 16; ti.cy = (uv >> 22) & 0x1ff;
    int semimode = (g.texpage >> 5) & 3;
    int flipx = (g.texpage >> 12) & 1, flipy = (g.texpage >> 13) & 1;
    u16 flat = shade(r, gg, b, 0, 0, 0);
    DS ds = ds_now();
    if (!glmode) {   /* one queued command for the workers (rect_run), into vram and the high-resolution copy */
        int x1 = x0 + w - 1, y1 = y0 + h - 1, cx0 = x0 < ds.dx1 ? ds.dx1 : x0, cy0 = y0 < ds.dy1 ? ds.dy1 : y0;
        if (x1 > ds.dx2) x1 = ds.dx2; if (y1 > ds.dy2) y1 = ds.dy2;
        if (w <= 0 || h <= 0 || cx0 > x1 || cy0 > y1) return;
        u16 wm[32] = { 0 }, rm[32] = { 0 };
        hz_box(wm, cx0, cy0, x1, y1);
        if (textured) hz_tex(rm, &ti);
        if (hz_take(wm, rm)) {
            Cmd *k = hi_cmd(C_RECT);
            k->ds = ds; k->layers = (u8)(L_VRAM | (HS > 1 ? L_HIRES : 0));
            k->x = x0; k->y = y0; k->w = w; k->h = h;
            k->v[0].r = r; k->v[0].g = gg; k->v[0].b = b; k->v[0].u = (int)(uv & 0xff); k->v[0].v = (int)((uv >> 8) & 0xff);
            k->ti = ti; k->textured = textured != 0; k->raw = raw != 0; k->semi = semi != 0; k->semimode = (u8)semimode;
            k->flipx = (u8)flipx; k->flipy = (u8)flipy;
            q_vram++;
            return;
        }
        /* it reads vram it writes (the queue is empty now): one pixel after another, as before */
    }
    for (int yy = 0; yy < h; yy++) {
        int y = y0 + yy; if (y < g.dy1 || y > g.dy2) continue;
        for (int xx = 0; xx < w; xx++) {
            int x = x0 + xx; if (x < g.dx1 || x > g.dx2) continue;
            if (textured) {
                int u = (int)(uv & 0xff) + (flipx ? -xx : xx), v = (int)((uv >> 8) & 0xff) + (flipy ? -yy : yy);
                u16 t = texel(&ds, &ti, u, v);
                if (!t) continue;
                u16 col = raw ? t : modulate(t, r, gg, b, x, y, 0);
                if (glmode) plot1(x, y, col, semi && (t & 0x8000), semimode); else plot(x, y, col, semi && (t & 0x8000), semimode);
            } else if (glmode) plot1(x, y, flat, semi, semimode); else plot(x, y, flat, semi, semimode);
        }
    }
    if (glmode && w > 0 && h > 0) {   /* the graphics card draws the whole rectangle at once */
        GPrim p; memset(&p, 0, sizeof p);
        p.kind = GK_RECT; p.x = x0; p.y = y0; p.w = w; p.h = h;
        p.u0 = (int)(uv & 0xff); p.v0 = (int)((uv >> 8) & 0xff); p.flipx = flipx; p.flipy = flipy;
        p.r = r; p.g = gg; p.b = b;
        p.textured = textured != 0; p.raw = raw != 0; p.semi = semi != 0; p.semimode = semimode;
        p.tx = ti.tx; p.ty = ti.ty; p.depth = ti.depth; p.cx = ti.cx; p.cy = ti.cy;
        p.tw[0] = ds.tw_mask_x; p.tw[1] = ds.tw_mask_y; p.tw[2] = ds.tw_off_x; p.tw[3] = ds.tw_off_y;
        p.clip[0] = ds.dx1; p.clip[1] = ds.dy1; p.clip[2] = ds.dx2; p.clip[3] = ds.dy2;
        gfx->r_dirty(y0, y0 + h - 1); gfx->r_submit(&p);
    }
}

static void line(int x0, int y0, int x1, int y1, u32 c0, u32 c1, int gouraud, int semi) {
    if (!glmode) {   /* it writes vram directly (plot): queued vram drawing, or a queued read of what it covers, goes first */
        u16 w[32] = { 0 };
        hz_box(w, (x0 < x1 ? x0 : x1) < g.dx1 ? g.dx1 : (x0 < x1 ? x0 : x1), (y0 < y1 ? y0 : y1) < g.dy1 ? g.dy1 : (y0 < y1 ? y0 : y1),
               (x0 > x1 ? x0 : x1) > (int)g.dx2 ? (int)g.dx2 : (x0 > x1 ? x0 : x1), (y0 > y1 ? y0 : y1) > (int)g.dy2 ? (int)g.dy2 : (y0 > y1 ? y0 : y1));
        if (q_vram || hz_meet(w, hz_r)) hi_flush();
    }
    int dx = x1 - x0, dy = y1 - y0;
    if ((dx < 0 ? -dx : dx) >= 1024 || (dy < 0 ? -dy : dy) >= 512) return;
    int steps = (dx < 0 ? -dx : dx) > (dy < 0 ? -dy : dy) ? (dx < 0 ? -dx : dx) : (dy < 0 ? -dy : dy);
    int semimode = (g.texpage >> 5) & 3, dith = (g.texpage >> 9) & 1 && gouraud;
    for (int i = 0; i <= steps; i++) {
        int x = steps ? x0 + (dx * i + (dx >= 0 ? steps / 2 : -steps / 2)) / steps : x0;
        int y = steps ? y0 + (dy * i + (dy >= 0 ? steps / 2 : -steps / 2)) / steps : y0;
        if (x < g.dx1 || x > g.dx2 || y < g.dy1 || y > g.dy2) continue;
        int r = c0 & 0xff, gg = (c0 >> 8) & 0xff, b = (c0 >> 16) & 0xff;
        if (gouraud && steps) {
            r += ((int)(c1 & 0xff) - r) * i / steps;
            gg += ((int)((c1 >> 8) & 0xff) - gg) * i / steps;
            b += ((int)((c1 >> 16) & 0xff) - b) * i / steps;
        }
        plot(x, y, shade(r, gg, b, x, y, dith), semi, semimode);
    }
}

/* ---------------------------------------------------------- GP0 ------- */
static int cmd_len(u32 w) {
    u32 op = w >> 24;
    if (op >= 0x20 && op < 0x40) {
        int n = (op & 8) ? 4 : 3;
        return 1 + n * (1 + ((op & 4) ? 1 : 0)) + ((op & 0x10) ? n - 1 : 0);
    }
    if (op >= 0x40 && op < 0x60) return (op & 0x10) ? 4 : 3;
    if (op >= 0x60 && op < 0x80) return 2 + ((op & 4) ? 1 : 0) + (((op >> 3) & 3) == 0 ? 1 : 0);
    if (op == 0x02) return 3;
    if (op >= 0x80 && op < 0xa0) return 4;
    if (op >= 0xa0 && op < 0xc0) return 3;
    if (op >= 0xc0 && op < 0xe0) return 3;
    return 1;
}
int gpu_cmd_len(u32 w) { return cmd_len(w); }   /* mem.c: the HUD part's words, read as the GPU reads them */
int gpu_gp0_idle(void) { return !fifo_n && !poly_line && !xfer_in.active; }   /* mem.c: the next word starts a command */

static void exec_cmd(void) {
    { extern unsigned g_stat_prims; g_stat_prims++; }
    u32 w = fifo[0], op = w >> 24;
    if (op >= 0x20 && op < 0x40) { cmd_polygon(); return; }
    if (op >= 0x40 && op < 0x60) {
        int gouraud = op & 0x10, semi = op & 2;
        u32 c0 = fifo[0], c1 = gouraud ? fifo[2] : fifo[0];
        u32 p0 = fifo[1], p1 = gouraud ? fifo[3] : fifo[2];
        line(sx11(p0) + g.ox, sx11(p0 >> 16) + g.oy, sx11(p1) + g.ox, sx11(p1 >> 16) + g.oy, c0, c1, gouraud, semi);
        if (op & 8) poly_line = 1;  /* polyline: keep consuming vertices */
        return;
    }
    if (op >= 0x60 && op < 0x80) { cmd_rect(); return; }
    switch (op) {
    case 0x02: {
        u32 c = fifo[0];
        u16 col = (u16)(((c >> 3) & 31) | (((c >> 11) & 31) << 5) | (((c >> 19) & 31) << 10));
        int x = fifo[1] & 0x3f0, y = (fifo[1] >> 16) & 0x1ff;
        int ww = ((fifo[2] & 0x3ff) + 15) & ~15, hh = (fifo[2] >> 16) & 0x1ff;
        hi_flush();   /* queued polygons sample textures from vram: draw them before it changes */
        for (int yy = 0; yy < hh; yy++) for (int xx = 0; xx < ww; xx++) VR(x + xx, y + yy) = col;
        if (glmode) {
            GPrim p; memset(&p, 0, sizeof p);
            p.kind = GK_FILL; p.x = x; p.y = y; p.w = ww; p.h = hh; p.col = col;
            gfx->r_dirty(y, y + hh - 1); gfx->r_submit(&p);
        } else if (HS > 1) { Cmd *k = hi_cmd(C_FILL); k->x = x; k->y = y; k->w = ww; k->h = hh; k->col = col; }
        return;
    }
    case 0x01: case 0x00: case 0x1f: return;
    case 0xe1: g.texpage = w & 0x3fff; return;
    case 0xe2: g.tw_mask_x = w & 31; g.tw_mask_y = (w >> 5) & 31; g.tw_off_x = (w >> 10) & 31; g.tw_off_y = (w >> 15) & 31; return;
    case 0xe3: g.dx1 = w & 0x3ff; g.dy1 = (w >> 10) & 0x1ff; return;
    case 0xe4: g.dx2 = w & 0x3ff; g.dy2 = (w >> 10) & 0x1ff; return;
    case 0xe5: g.ox = sx11(w); g.oy = sx11(w >> 11); return;
    case 0xe6: g.set_mask = w & 1; g.check_mask = (w >> 1) & 1; if (glmode) gfx->r_mask(g.set_mask, g.check_mask); return;
    }
    if (op >= 0x80 && op < 0xa0) {
        int sx = fifo[1] & 0x3ff, sy = (fifo[1] >> 16) & 0x1ff, dx = fifo[2] & 0x3ff, dy = (fifo[2] >> 16) & 0x1ff;
        int ww = ((fifo[3] - 1) & 0x3ff) + 1, hh = (((fifo[3] >> 16) - 1) & 0x1ff) + 1;
        hi_flush();   /* before vram changes: queued polygons still need the old texture data */
        for (int yy = 0; yy < hh; yy++) for (int xx = 0; xx < ww; xx++) {
            u16 s = VR(sx + xx, sy + yy); u16 *d = &VR(dx + xx, dy + yy);
            if (g.check_mask && (*d & 0x8000)) continue;
            *d = s | (g.set_mask ? 0x8000 : 0);
        }
        if (glmode) {
            GPrim p; memset(&p, 0, sizeof p);
            p.kind = GK_COPY; p.x = dx; p.y = dy; p.w = ww; p.h = hh; p.sx = sx; p.sy = sy;
            gfx->r_dirty(dy, dy + hh - 1); gfx->r_submit(&p);
        } else if (HS > 1) for (int yy = 0; yy < hh * HS; yy++) for (int xx = 0; xx < ww * HS; xx++) {
            u16 s = HV(sx * HS + xx, sy * HS + yy); u16 *d = &HV(dx * HS + xx, dy * HS + yy);
            if (g.check_mask && (*d & 0x8000)) continue;
            *d = s | (g.set_mask ? 0x8000 : 0);
        }
        return;
    }
    if (op >= 0xa0 && op < 0xc0) {
        xfer_in.x = fifo[1] & 0x3ff; xfer_in.y = (fifo[1] >> 16) & 0x1ff;
        xfer_in.w = ((fifo[2] - 1) & 0x3ff) + 1; xfer_in.h = (((fifo[2] >> 16) - 1) & 0x1ff) + 1;
        xfer_in.cx = xfer_in.cy = 0; xfer_in.active = 1;
        hi_flush();   /* the upload rewrites vram pixel by pixel: draw queued polygons that sample it first */
        return;
    }
    if (op >= 0xc0 && op < 0xe0) {
        xfer_out.x = fifo[1] & 0x3ff; xfer_out.y = (fifo[1] >> 16) & 0x1ff;
        xfer_out.w = ((fifo[2] - 1) & 0x3ff) + 1; xfer_out.h = (((fifo[2] >> 16) - 1) & 0x1ff) + 1;
        xfer_out.cx = xfer_out.cy = 0; xfer_out.active = 1;
        return;
    }
}

static void xfer_pixel(u16 p) {
    if (glmode) plot1(xfer_in.x + xfer_in.cx, xfer_in.y + xfer_in.cy, p, 0, 0);   /* the picture gets the finished box below */
    else {   /* the queue was drained when the upload began, and nothing is queued during it: write both pictures here */
        int x = xfer_in.x + xfer_in.cx, y = xfer_in.y + xfer_in.cy;
        DS s = ds_now();
        put(&s, &VR(x, y), p, 0, 0);
        if (HS > 1) for (int j = 0; j < HS; j++) for (int i = 0; i < HS; i++) put(&s, &HV(x * HS + i, y * HS + j), p, 0, 0);
    }
    if (++xfer_in.cx >= xfer_in.w) {
        xfer_in.cx = 0;
        if (++xfer_in.cy >= xfer_in.h) {
            xfer_in.active = 0;
            if (glmode) {
                GPrim b; memset(&b, 0, sizeof b);
                b.kind = GK_BLIT; b.x = xfer_in.x; b.y = xfer_in.y; b.w = xfer_in.w; b.h = xfer_in.h;
                gfx->r_dirty(xfer_in.y, xfer_in.y + xfer_in.h - 1); gfx->r_submit(&b);
                gfx->r_flush();   /* the box is copied from vram as it is now: later drawing must not be in it, or it is applied twice */
            }
        }
    }
}

static u32 pl_prev_xy, pl_prev_col, pl_col; static int pl_state;

void gpu_write_gp0(u32 v) {
    if (xfer_in.active) {
        xfer_pixel((u16)v);
        if (xfer_in.active) xfer_pixel((u16)(v >> 16));
        return;
    }
    if (poly_line) {
        u32 op = fifo[0] >> 24; int gouraud = op & 0x10;
        if ((v & 0xf000f000u) == 0x50005000u) { poly_line = 0; pl_state = 0; return; }
        if (pl_state == 0) {
            pl_prev_xy = gouraud ? fifo[3] : fifo[2];
            pl_prev_col = gouraud ? fifo[2] : fifo[0];
            pl_state = 1;
        }
        if (gouraud && pl_state == 1) { pl_col = v; pl_state = 2; return; }
        u32 col = gouraud ? pl_col : fifo[0];
        line(sx11(pl_prev_xy) + g.ox, sx11(pl_prev_xy >> 16) + g.oy, sx11(v) + g.ox, sx11(v >> 16) + g.oy,
             pl_prev_col, col, gouraud, op & 2);
        pl_prev_xy = v; pl_prev_col = col; pl_state = 1;
        return;
    }
    if (fifo_n == 0) fifo_need = cmd_len(v);
    fifo[fifo_n++] = v;
    if (fifo_n >= fifo_need) { exec_cmd(); fifo_n = 0; }
}

u32 gpu_read(void) {
    if (xfer_out.active) {
        if (!glmode && q_vram) hi_flush();   /* the read-back is of vram as drawn so far */
        u32 r = 0;
        for (int k = 0; k < 2; k++) {
            u16 p = VR(xfer_out.x + xfer_out.cx, xfer_out.y + xfer_out.cy);
            r |= (u32)p << (16 * k);
            if (++xfer_out.cx >= xfer_out.w) { xfer_out.cx = 0; if (++xfer_out.cy >= xfer_out.h) { xfer_out.active = 0; break; } }
        }
        g.gpuread = r;
    }
    return g.gpuread;
}

void gpu_write_gp1(u32 v) {
    u32 op = (v >> 24) & 0x3f;
    switch (op) {
    case 0x00: if (!glmode) hi_flush(); gpu_init(); gl_mask_sync(); fifo_n = 0; xfer_in.active = xfer_out.active = 0; poly_line = 0; break;
    case 0x01: fifo_n = 0; xfer_in.active = 0; poly_line = 0; break;
    case 0x02: break;
    case 0x03: g.disp_off = v & 1; break;
    case 0x04: g.dma_dir = v & 3; break;
    case 0x05: if (g.disp_x != (v & 0x3fe) || g.disp_y != ((v >> 10) & 0x1ff)) { extern void cpu_flip(void); cpu_flip(); }
        g.disp_x = v & 0x3fe; g.disp_y = (v >> 10) & 0x1ff; break;
    case 0x06: g.hr1 = v & 0xfff; g.hr2 = (v >> 12) & 0xfff; break;
    case 0x07: g.vr1 = v & 0x3ff; g.vr2 = (v >> 10) & 0x3ff; break;
    case 0x08: g.dmode = v & 0xff; break;
    case 0x10:
        switch (v & 7) {
        case 2: g.gpuread = g.tw_mask_x | (g.tw_mask_y << 5) | (g.tw_off_x << 10) | (g.tw_off_y << 15); break;
        case 3: g.gpuread = g.dx1 | (g.dy1 << 10); break;
        case 4: g.gpuread = g.dx2 | (g.dy2 << 10); break;
        case 5: g.gpuread = (g.ox & 0x7ff) | ((g.oy & 0x7ff) << 11); break;
        case 7: g.gpuread = 2; break;
        }
        break;
    }
}

u32 gpu_stat(void) {
    u32 s = g.texpage & 0x7ff;
    s |= (u32)g.set_mask << 11 | (u32)g.check_mask << 12;
    s |= (g.texpage & 0x800) << 4;
    u32 hres = g.dmode & 3, hr2 = (g.dmode >> 6) & 1;
    s |= hr2 << 16 | hres << 17 | ((g.dmode >> 2) & 1) << 19 | ((g.dmode >> 3) & 1) << 20;
    s |= ((g.dmode >> 4) & 1) << 21 | ((g.dmode >> 5) & 1) << 22 | (u32)g.disp_off << 23;
    s |= 0x1c000000u;                      /* ready for cmd / vram send / dma */
    s |= (u32)g.dma_dir << 29;
    if (g.dma_dir == 1 || g.dma_dir == 2) s |= 1u << 25;
    if (g.dma_dir == 3) s |= 1u << 25;
    u64 line = (cpu.cycles % CYCLES_PER_FRAME) / CYCLES_PER_LINE;
    int interlace = (g.dmode >> 5) & 1;
    if (interlace) { if (frame_field) s |= 1u << 31; s |= frame_field << 13; }
    else if (line & 1) s |= 1u << 31;
    return s;
}

void gpu_vblank(void) { frame_field ^= 1; }

void gpu_display_area(DisplayArea *d) {
    static const int widths[4] = { 256, 320, 512, 640 };
    int w = (g.dmode & 0x40) ? 368 : widths[g.dmode & 3];
    int h = ((g.dmode & 0x24) == 0x24) ? 480 : 240;
    int vis = (int)(g.vr2 - g.vr1);
    if (h == 480) vis *= 2;
    if (vis > 0 && vis < h) h = vis;
    d->x = g.disp_x; d->y = g.disp_y; d->w = w; d->h = h;
    d->depth24 = (g.dmode >> 4) & 1;
    d->enabled = !g.disp_off;
}
