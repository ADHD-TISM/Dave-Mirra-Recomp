/* Checks the graphics card's picture at the sizes scale = match asks for (runtime/pic_scale.h), on the OpenGL and the Vulkan
   renderer: scales that are not whole and differ across and down. For each window size: the display box is exactly the size asked
   for; an upload puts every console pixel on the picture pixels pic_scale.h gives it; sprites and triangles that touch on the
   console leave no gap and no overlap; the drawing area cuts at the same edges; a copy keeps detail finer than vram; and the
   window shows the picture unscaled. No game or disc is needed. From the repository root, on Linux (or MSYS2 with SDL2):
     gcc -DDM_SDL -I runtime tools/matchtest.c runtime/gfx_gl.c runtime/gfx_vk.c runtime/gpu_gl.c runtime/gpu_vk.c runtime/gfx_vk_spv.c \
       runtime/gl_stream.c runtime/plat_sdl.c -o build/matchtest $(sdl2-config --cflags --libs) -lGL -lm && build/matchtest gl && build/matchtest vulkan
   Without a screen: SDL_VIDEODRIVER=x11 xvfb-run -s "-screen 0 3840x2160x24" build/matchtest gl. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "hw.h"
#include "host.h"
#include "gfx.h"
u16 vram[512 * 1024];
int g_tap_hold;   /* plat_sdl.c reads it */
void host_hotkey(int which) { (void)which; }
void host_quit(void) { exit(0); }

static const GfxBackend *be;
static PicScale P; static int fails;
static unsigned rgb(unsigned p) { return (p & 31) << 19 | ((p >> 5) & 31) << 11 | ((p >> 10) & 31) << 3; }
static void report(const char *what, long bad) { printf("  %-46s %s", what, bad ? "FAIL" : "ok"); if (bad) { printf(" (%ld pixels)", bad); fails++; } puts(""); }
static GPrim prim(int kind) { GPrim p; memset(&p, 0, sizeof p); p.kind = kind; p.clip[2] = 1023; p.clip[3] = 511; return p; }
static void upload(void) { GPrim b = prim(GK_BLIT); b.w = 1024; b.h = 512; be->r_dirty(0, 511); be->r_submit(&b); be->r_flush(); }
static void clear(void) { GPrim f = prim(GK_FILL); f.w = 1024; f.h = 512; be->r_submit(&f); }
static unsigned *box(int x, int y, int w, int h, int *pw, int *ph) {
    static unsigned *buf; pic_box(P, x, y, w, h, pw, ph);
    buf = realloc(buf, (size_t)*pw * *ph * 4); if (!buf) exit(3);
    memset(buf, 0xaa, (size_t)*pw * *ph * 4); be->r_flush(); be->r_read(x, y, w, h, buf); return buf;
}
/* the console pixel shown at picture pixel k, straight from the definition: the last c with ceil(c * n / d) <= k */
static int owner(int k, int n, int d) { return (int)((long long)k * d / n); }
static void rect(int x, int y, int w, int h, int c) { GPrim p = prim(GK_RECT); p.x = x; p.y = y; p.w = w; p.h = h; p.r = p.g = p.b = c; p.semi = 1; p.semimode = 1; be->r_submit(&p); }
static void tri(const int v[6], int c) {
    GPrim p = prim(GK_TRI); p.semi = 1; p.semimode = 1;
    for (int i = 0; i < 3; i++) { p.vx[i] = v[2 * i]; p.vy[i] = v[2 * i + 1]; p.vr[i] = p.vg[i] = p.vb[i] = c; }
    be->r_submit(&p);
}

static void at_size(int w, int h, int cw, int ch) {
    int pw, ph; unsigned *b; long bad; const int X = 40, Y = 8;
    P = pic_fit(w, h, cw, ch, be->max_picture() ? be->max_picture() : 16384);
    printf("%dx%d from %dx%d (%d/%d across, %d/%d down)\n", w, h, cw, ch, P.xn, P.xd, P.yn, P.yd);
    if (!be->r_init(P)) { report("the renderer makes the picture", 1); return; }
    be->r_mask(0, 0);
    pic_box(P, 0, 0, cw, ch, &pw, &ph); report("the picture is the size asked for", pw != w || ph != h);
    pic_box(P, X, Y, cw, ch, &pw, &ph); report("and so is a box elsewhere in vram", pw != w || ph != h);

    upload(); b = box(0, 0, cw, ch, &pw, &ph); bad = 0;
    for (int j = 0; j < ph; j++) for (int i = 0; i < pw; i++)
        bad += (b[(size_t)j * pw + i] & 0xffffff) != rgb(vram[owner(j, P.yn, P.yd) * 1024 + owner(i, P.xn, P.xd)]);
    report("an upload shows each pixel in its place", bad);

    /* added light: a gap stays 0, an overlap is twice as bright */
    clear(); for (int y = 0; y < 60; y += 5) for (int x = 0; x < 98; x += 7) rect(X + x, Y + y, 7, 5, 64);
    b = box(X, Y, 98, 60, &pw, &ph); bad = 0;
    for (long i = 0; i < (long)pw * ph; i++) bad += (b[i] & 0xffffff) != 0x404040;
    report("touching sprites: no gap, no overlap", bad);

    clear(); rect(X, Y, 33, 60, 64);   /* a sprite, then a flat polygon in two triangles, then a sprite */
    { int a[6] = { X + 33, Y, X + 66, Y, X + 33, Y + 60 }, c[6] = { X + 66, Y, X + 66, Y + 60, X + 33, Y + 60 }; tri(a, 64); tri(c, 64); }
    rect(X + 66, Y, 32, 60, 64);
    b = box(X, Y, 98, 60, &pw, &ph); bad = 0;
    for (long i = 0; i < (long)pw * ph; i++) bad += (b[i] & 0xffffff) != 0x404040;
    report("sprites against polygons: no gap, no overlap", bad);

    /* two halves of the screen, each cut by its drawing area */
    clear(); for (int k = 0; k < 2; k++) {
        GPrim p = prim(GK_RECT); p.x = -20; p.y = -20; p.w = 1000; p.h = 500; p.r = p.g = p.b = 64; p.semi = 1; p.semimode = 1;
        p.clip[0] = k ? 161 : 0; p.clip[2] = k ? cw - 1 : 160; p.clip[3] = ch - 1; be->r_submit(&p);
    }
    b = box(0, 0, cw, ch, &pw, &ph); bad = 0;
    for (long i = 0; i < (long)pw * ph; i++) bad += (b[i] & 0xffffff) != 0x404040;
    report("drawing areas meet, full screen covered", bad);

    /* a textured sprite never shows a texel from outside its texture */
    { static u16 save[64][64]; for (int j = 0; j < 64; j++) for (int i = 0; i < 64; i++) { save[j][i] = vram[(256 + j) * 1024 + 640 + i];
        vram[(256 + j) * 1024 + 640 + i] = i >= 8 && i < 40 && j >= 8 && j < 40 ? 0x03e0 : 0x001f; }
      bad = 0;
      for (int x = 0; x < 40; x++) {
        clear(); GPrim p = prim(GK_RECT); p.x = X + x; p.y = Y + x; p.w = p.h = 32; p.u0 = p.v0 = 8; p.textured = p.raw = 1; p.tx = 640; p.ty = 256; p.depth = 2;
        be->r_dirty(256, 319); be->r_submit(&p); b = box(X + x, Y + x, 32, 32, &pw, &ph);
        for (long i = 0; i < (long)pw * ph; i++) bad += (b[i] & 0xffffff) != rgb(0x03e0);
      }
      report("a sprite shows no texel from beside it", bad);
      for (int j = 0; j < 64; j++) for (int i = 0; i < 64; i++) vram[(256 + j) * 1024 + 640 + i] = save[j][i]; }

    /* a copy of a slanted edge by a distance that is whole in the picture: the same pixels */
    clear(); { int a[6] = { 10, 10, 90, 30, 20, 90 }; tri(a, 200); }
    { int n; unsigned *s; int dx = P.xd * ((100 + P.xd - 1) / P.xd), dy = P.yd * ((100 + P.yd - 1) / P.yd);
      if (dx + 100 <= 1024 && dy + 100 <= 512) {
        s = box(0, 0, 100, 100, &pw, &ph); unsigned *keep = malloc((size_t)pw * ph * 4); memcpy(keep, s, (size_t)pw * ph * 4);
        GPrim c = prim(GK_COPY); c.x = dx; c.y = dy; c.w = c.h = 100; be->r_submit(&c);
        b = box(dx, dy, 100, 100, &n, &ph); bad = n != pw;
        for (long i = 0; !bad && i < (long)pw * ph; i++) bad += (b[i] ^ keep[i]) & 0xffffff ? 1 : 0;
        report("a copy keeps detail finer than vram", bad); free(keep);
      } }

    int cwin, chin; plat_client_size(&cwin, &chin);
    if (w <= cwin && h <= chin) {
        upload(); be->r_flush();
        GfxFrame f; memset(&f, 0, sizeof f); f.on_gpu = 1; f.box[2] = cw; f.box[3] = ch; f.fb_w = f.w = w; f.fb_h = f.h = h; f.cw = cwin; f.ch = chin; f.grab = 1; f.upscale = 1; f.filter = 1;
        be->present(&f); int gw = 0, gh = 0; const uint32_t *g = be->grab(&gw, &gh); bad = !g;
        b = box(0, 0, cw, ch, &pw, &ph);
        int ox = (cwin - w) / 2, oy = chin - h - (chin - h) / 2;   /* (chin - h) / 2 from the bottom */
        for (int j = 0; g && j < h; j++) for (int i = 0; i < w; i++) bad += ((g[(size_t)(j + oy) * gw + i + ox] ^ b[(size_t)j * pw + i]) & 0xffffff) != 0;
        report("the window shows it pixel for pixel", bad);
    }
}
int main(int argc, char **argv) {
    be = argc > 1 && !strcmp(argv[1], "vulkan") ? &gfx_vk_backend : &gfx_gl_backend;
    plat_init();
    if (!be->init(1920, 1080, "matchtest")) { printf("%s cannot start\n", be->name); return 2; }
    srand(7); for (int i = 0; i < 512 * 1024; i++) vram[i] = (u16)(rand() & 0x7fff);
    static const int t[][4] = { { 1440, 1080, 320, 240 }, { 1920, 1080, 320, 240 }, { 1920, 1080, 512, 240 }, { 2560, 1440, 320, 240 }, { 3440, 1440, 320, 240 },
        { 3440, 1440, 368, 240 }, { 2880, 2160, 320, 240 }, { 3840, 2160, 320, 240 }, { 3840, 2160, 512, 240 }, { 2880, 2160, 640, 480 }, { 1067, 801, 320, 240 }, { 1283, 777, 512, 224 } };
    int from = argc > 2 ? atoi(argv[2]) : 0, to = argc > 2 ? from + 1 : (int)(sizeof t / sizeof *t);
    for (int i = from; i < to; i++) at_size(t[i][0], t[i][1], t[i][2], t[i][3]);
    printf(fails ? "FAILURES: %d\n" : "all ok\n", fails);
    return fails != 0;
}
