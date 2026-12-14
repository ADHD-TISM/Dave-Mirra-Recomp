/* Geometry Transformation Engine (COP2). */
#include <math.h>
#include "psx.h"
#include "near_clip.h"
#include "game.h"   /* GAME_VERTEX_Y_*: how the game rewrites a corner's y before the GPU gets it (near clipping) */

static s32 d[32];   /* data registers */
static s32 c[32];   /* control registers */
static u32 flag;

/* data register aliases */
#define VX(i) ((s16)d[(i) * 2])
#define VY(i) ((s16)(d[(i) * 2] >> 16))
#define VZ(i) ((s16)d[(i) * 2 + 1])
#define RGBC d[6]
#define OTZ d[7]
#define IR0 d[8]
#define IR1 d[9]
#define IR2 d[10]
#define IR3 d[11]
#define SXY(i) d[12 + (i)]
#define SZ(i) d[16 + (i)]
#define RGB(i) d[20 + (i)]
#define MAC0 d[24]
#define MAC1 d[25]
#define MAC2 d[26]
#define MAC3 d[27]

/* control register aliases */
#define M(m, r, col) ((s16)(((r) * 3 + (col)) & 1 ? c[(m) * 8 + (((r) * 3 + (col)) >> 1)] >> 16 : c[(m) * 8 + (((r) * 3 + (col)) >> 1)]))
#define TR(i) c[5 + (i)]
#define BK(i) c[13 + (i)]
#define FC(i) c[21 + (i)]
#define OFX c[24]
#define OFY c[25]
#define H ((u16)c[26])
#define DQA ((s16)c[27])
#define DQB c[28]
#define ZSF3 ((s16)c[29])
#define ZSF4 ((s16)c[30])

static u8 unr[0x101];
static int unr_ready;

static void init_unr(void) {
    for (int i = 0; i < 0x101; i++) {
        int v = (0x40000 / (i + 0x100) + 1) / 2 - 0x101;
        unr[i] = (u8)(v < 0 ? 0 : v);
    }
    unr_ready = 1;
}

/* ---- saturation helpers ---- */
static s64 A(int i, s64 v) {
    if (v > 0x7ffffffffffLL) flag |= 1u << (31 - i);
    else if (v < -0x80000000000LL) flag |= 1u << (28 - i);
    return (s64)((u64)v << 20) >> 20;   /* wrap to 44 bits; the left shift unsigned (a negative one is undefined in C) */
}
/* the x << 12 of the hardware's sums is written x * 4096 below: the same value, defined for negative x too */
static s32 LmB(int i, s32 v, int lm) {
    s32 lo = lm ? 0 : -0x8000;
    if (v < lo) { flag |= 1u << (25 - i); return lo; }
    if (v > 0x7fff) { flag |= 1u << (25 - i); return 0x7fff; }
    return v;
}
static s32 LmC(int i, s32 v) {
    if (v < 0) { flag |= 1u << (22 - i); return 0; }
    if (v > 0xff) { flag |= 1u << (22 - i); return 0xff; }
    return v;
}
static s32 LmD(s64 v) {
    if (v < 0) { flag |= 1u << 18; return 0; }
    if (v > 0xffff) { flag |= 1u << 18; return 0xffff; }
    return (s32)v;
}
static s64 F(s64 v) {
    if (v > 0x7fffffffLL) flag |= 1u << 16;
    else if (v < -0x80000000LL) flag |= 1u << 15;
    return v;
}
static s32 LmG(int i, s64 v) {
    if (v < -0x400) { flag |= 1u << (15 - i); return -0x400; }
    if (v > 0x3ff) { flag |= 1u << (15 - i); return 0x3ff; }
    return (s32)v;
}
static s32 LmH(s64 v) {
    if (v < 0) { flag |= 1u << 12; return 0; }
    if (v > 0x1000) { flag |= 1u << 12; return 0x1000; }
    return (s32)v;
}

static void mac123(s64 a, s64 b, s64 cc, int sh) {
    MAC1 = (s32)(A(1, a) >> sh); MAC2 = (s32)(A(2, b) >> sh); MAC3 = (s32)(A(3, cc) >> sh);
}
static void ir123(int lm) { IR1 = LmB(1, MAC1, lm); IR2 = LmB(2, MAC2, lm); IR3 = LmB(3, MAC3, lm); }

static void push_color(void) {
    RGB(0) = RGB(1); RGB(1) = RGB(2);
    RGB(2) = (s32)(((u32)RGBC & 0xff000000u) | ((u32)LmC(3, MAC3 >> 4) << 16) |
                   ((u32)LmC(2, MAC2 >> 4) << 8) | (u32)LmC(1, MAC1 >> 4));
}

static u32 gte_divide(u32 h, u32 sz3) {
    if (h < sz3 * 2) {
        int z = 0; while (z < 16 && !((sz3 << z) & 0x8000)) z++;
        u64 n = (u64)h << z; u32 dd = sz3 << z;
        u32 u = unr[(dd - 0x7fc0) >> 7] + 0x101;
        dd = (0x2000080 - dd * u) >> 8;
        dd = (0x0000080 + dd * u) >> 8;
        u64 r = (n * dd + 0x8000) >> 16;
        return r > 0x1ffff ? 0x1ffff : (u32)r;
    }
    flag |= 1u << 17;
    return 0x1ffff;
}

/* Widescreen: the host squeezes the projected X by g_ws_kq/65536 about the screen centre, then stretches the
   picture to the wider shape, so 3D keeps its proportions and the sides show more of the scene. */
int g_ws_kq = 65536;
/* The screen positions projected since the last 3D drawing list, kept while widescreen is on. The game puts some 3D
   models in the drawing slots of the HUD (those it wants in front, and anything very near the camera); gpu.c squeezes
   what is drawn from those slots, and must leave alone a polygon whose corners all came out of the GTE: its x is
   squeezed already. A small table with linear probing; when a place is not found within 8 steps the value is not
   kept, and that corner then counts as flat. */
#define SXY_SLOTS 32768
static u32 sxy_tab[SXY_SLOTS]; static u8 sxy_used[SXY_SLOTS]; static int sxy_n;
static void sxy_note(u32 v) {
    u32 h = (v * 2654435761u) >> 17;
    for (int i = 0; i < 8; i++, h = (h + 1) & (SXY_SLOTS - 1)) {
        if (!sxy_used[h]) { sxy_used[h] = 1; sxy_tab[h] = v; sxy_n++; return; }
        if (sxy_tab[h] == v) return;
    }
}
int gte_sxy_seen(u32 v) {
    u32 h = (v * 2654435761u) >> 17;
    for (int i = 0; i < 8 && sxy_used[h]; i++, h = (h + 1) & (SXY_SLOTS - 1)) if (sxy_tab[h] == v) return 1;
    return 0;
}
/* Widescreen near clipping (near_clip.h): every corner projected since the last 3D list, by its screen word.
   Linear probing as above; a word that two different corners gave is marked and then not used. */
#define NEAR_SLOTS 32768
static struct { u32 key; s32 x, y, z, ofx, ofy, h, kq; u8 used, bad, exact; } near_tab[NEAR_SLOTS];
static int near_n;
__attribute__((unused)) static void near_note(u32 key, s64 x, s64 y, s64 z, int exact) {   /* unused without GAME_NEAR_CLIP */
    s32 cx = (s32)(x > 0x7fffffff ? 0x7fffffff : x < -0x7fffffff ? -0x7fffffff : x);
    s32 cy = (s32)(y > 0x7fffffff ? 0x7fffffff : y < -0x7fffffff ? -0x7fffffff : y);
    s32 cz = (s32)(z > 0x7fffffff ? 0x7fffffff : z < -0x7fffffff ? -0x7fffffff : z);
    u32 h = (key * 2654435761u) >> 17;
    for (int i = 0; i < 8; i++, h = (h + 1) & (NEAR_SLOTS - 1)) {
        if (!near_tab[h].used) {
            near_tab[h].used = 1; near_tab[h].bad = 0; near_tab[h].key = key; near_tab[h].exact = (u8)exact;
            near_tab[h].x = cx; near_tab[h].y = cy; near_tab[h].z = cz;
            near_tab[h].ofx = OFX; near_tab[h].ofy = OFY; near_tab[h].h = H; near_tab[h].kq = g_ws_kq;
            near_n++; return;
        }
        if (near_tab[h].key == key) {
            if (near_tab[h].x != cx || near_tab[h].y != cy || near_tab[h].z != cz) near_tab[h].bad = 1;
            return;
        }
    }
}
static int near_get(u32 key, NearVtx *o) {
    u32 h = (key * 2654435761u) >> 17;
    for (int i = 0; i < 8 && near_tab[h].used; i++, h = (h + 1) & (NEAR_SLOTS - 1))
        if (near_tab[h].key == key) {
            if (near_tab[h].bad) return 0;
            o->x = near_tab[h].x; o->y = near_tab[h].y; o->z = near_tab[h].z; o->ofx = near_tab[h].ofx; o->ofy = near_tab[h].ofy;
            o->h = near_tab[h].h; o->kq = near_tab[h].kq; o->exact = near_tab[h].exact; o->ymode = 0;
            o->sx = (s16)key; o->sy = (s16)(key >> 16);
            return 1;
        }
    return 0;
}
#ifdef GAME_NEAR_CLIP
int near_clip_on(void) { return g_ws_kq != 65536; }
#else
int near_clip_on(void) { return 0; }   /* this game has no "near_clip" in its profile */
#endif
/* a half of a screen word as it may be meant: as it is, and (when its top two bits differ, so they cannot be a sign)
   with them taken off as flags, a 14-bit number. -> how many */
static int near_halves(u32 half, s32 *c) {
    s32 raw = (s16)half;
    c[0] = raw;
    if ((half & 0xc000) == 0 || (half & 0xc000) == 0xc000) return 1;
    c[1] = raw & 0x3fff; c[2] = (raw & 0x3fff) - 0x4000;
    return 3;
}
int gte_near_find(u32 word, NearVtx *out) {
    if (!near_n) return 0;
    s32 xs[3], ys[3]; int nx = near_halves(word & 0xffffu, xs), ny = near_halves(word >> 16, ys), found = 0; NearVtx t;
    /* exactly one corner may answer, by any reading: a word that two corners could have given is not used */
    for (int a = 0; a < nx; a++) {
        u32 lo = (u32)xs[a] & 0xffffu;
        for (int b = 0; b < ny; b++) {
            if (near_get(lo | ((u32)ys[b] << 16), &t)) { if (found) return 0; *out = t; found = 1; }
#ifdef GAME_VERTEX_Y_ADD
            for (int k = 0; k < (1 << GAME_VERTEX_Y_SHIFT); k++) {   /* the game wrote y as (y + ADD) >> SHIFT */
                s32 y = ys[b] * (1 << GAME_VERTEX_Y_SHIFT) - GAME_VERTEX_Y_ADD + k;
                if (y < -0x8000 || y > 0x7fff) continue;
                if (near_get(lo | ((u32)y << 16), &t)) { if (found) return 0; *out = t; out->ymode = 1; found = 1; }
            }
#endif
        }
    }
    return found;
}
void near_project(const NearVtx *v, s32 x, s32 y, s32 z, s64 *sx16, s32 *sy) {
    double k = (double)v->h / (double)(z > 0 ? z : 1);
    double fx = (double)x * k * ((double)v->kq / 65536.0) + (double)v->ofx / 65536.0;
    double fy = (double)y * k + (double)v->ofy / 65536.0;
    const double lim = 1 << 20;   /* gpu.c cuts what is left to a band around the screen anyway */
    if (fx > lim) fx = lim; if (fx < -lim) fx = -lim; if (fy > lim) fy = lim; if (fy < -lim) fy = -lim;
    *sx16 = (s64)floor(fx * 65536.0);
    s32 yi = (s32)floor(fy);
#ifdef GAME_VERTEX_Y_ADD
    if (v->ymode) yi = (yi + GAME_VERTEX_Y_ADD) >> GAME_VERTEX_Y_SHIFT;
#endif
    *sy = yi;
}
/* Vertex precision (vertex_precision): the console draws a corner at the whole pixel the GTE rounds down to. Above 1x
   the picture has room for the rest, so every corner projected since the last 3D list keeps its fraction here, in
   eighths of a pixel (enough for 8x), by its screen word. A word two corners gave with different fractions is marked
   and then not used: both polygons that share an edge look up the same word and get the same answer, so the edge
   stays closed whatever is found. The table is emptied by moving to the next generation. */
int g_vertex_precision = 1, g_gte_prec_live;
#define PREC_SLOTS 32768
static struct { u32 key, gen; u8 fx, fy, bad; } prec_tab[PREC_SLOTS];
static u32 prec_gen = 1; static int prec_n;
static void prec_note(u32 key, int fx, int fy) {
    u32 h = (key * 2654435761u) >> 17;
    for (int i = 0; i < 8; i++, h = (h + 1) & (PREC_SLOTS - 1)) {
        if (prec_tab[h].gen != prec_gen) {
            prec_tab[h].gen = prec_gen; prec_tab[h].key = key; prec_tab[h].fx = (u8)fx; prec_tab[h].fy = (u8)fy; prec_tab[h].bad = 0;
            prec_n++; return;
        }
        if (prec_tab[h].key == key) {
            if (prec_tab[h].fx != fx || prec_tab[h].fy != fy) prec_tab[h].bad = 1;
            return;
        }
    }
}
static int prec_get(u32 key, int *fx, int *fy) {   /* 1 found, 0 not there, -1 there but not usable */
    u32 h = (key * 2654435761u) >> 17;
    for (int i = 0; i < 8 && prec_tab[h].gen == prec_gen; i++, h = (h + 1) & (PREC_SLOTS - 1))
        if (prec_tab[h].key == key) {
            if (prec_tab[h].bad) return -1;
            *fx = prec_tab[h].fx; *fy = prec_tab[h].fy;
            return 1;
        }
    return 0;
}
/* -> 1 and the fraction; 0 when no corner gave this word; -1 when one did but its fraction cannot be used (two corners
   gave the word with different fractions, or two readings answer). The outputs are written only on 1. */
int gte_prec_find(u32 word, int *out_x, int *out_y) {
    if (!prec_n) return 0;
    int fx0 = 0, fy0 = 0, *fx = &fx0, *fy = &fy0, found = 0;
#ifdef GAME_VERTEX_Y_ADD
    /* The game writes y as (Y + ADD) >> SHIFT: it draws its 3D at a fraction of the GTE's rows, so the word is read
       back to the GTE rows it can have come from (the word as it is would only match unrelated corners). Exactly one
       reading may answer, as in gte_near_find. The corner's place on the drawn rows is (Y + f + ADD) / 2^SHIFT. */
    s32 yw = (s16)(word >> 16);
    for (int k = 0; k < (1 << GAME_VERTEX_Y_SHIFT); k++) {
        s32 y = yw * (1 << GAME_VERTEX_Y_SHIFT) - GAME_VERTEX_Y_ADD + k;
        if (y < -0x8000 || y > 0x7fff) continue;
        int ax, ay, r = prec_get((word & 0xffffu) | ((u32)y << 16), &ax, &ay);
        if (r < 0) return -1;
        if (r > 0) {
            if (found) return -1;
            int low = (y + GAME_VERTEX_Y_ADD) & ((1 << GAME_VERTEX_Y_SHIFT) - 1);   /* the whole GTE rows the shift dropped */
            *fx = ax; *fy = ((low << 3) + ay) >> GAME_VERTEX_Y_SHIFT;
            found = 1;
        }
    }
#else
    found = prec_get(word, fx, fy);
    if (found < 0) return -1;
#endif
    if (found) { *out_x = fx0; *out_y = fy0; }
    return found;
}
static void prec_spoil(u32 key) {   /* the word stays found, its fraction unusable (-1) */
    u32 h = (key * 2654435761u) >> 17;
    for (int i = 0; i < 8 && prec_tab[h].gen == prec_gen; i++, h = (h + 1) & (PREC_SLOTS - 1))
        if (prec_tab[h].key == key) { prec_tab[h].bad = 1; return; }
}
/* mem.c: a corner word the HUD part of the list also uses. There it gets no fraction (gpu.c), so the 3D part must not
   give it one either: a model whose faces lie on both sides of the slot border keeps its shared edges closed. Every
   GTE row the word can be read back to is spoiled, as gte_prec_find reads it. */
void gte_prec_block(u32 word) {
    if (!prec_n) return;
#ifdef GAME_VERTEX_Y_ADD
    s32 yw = (s16)(word >> 16);
    for (int k = 0; k < (1 << GAME_VERTEX_Y_SHIFT); k++) {
        s32 y = yw * (1 << GAME_VERTEX_Y_SHIFT) - GAME_VERTEX_Y_ADD + k;
        if (y >= -0x8000 && y <= 0x7fff) prec_spoil((word & 0xffffu) | ((u32)y << 16));
    }
#else
    prec_spoil(word);
#endif
}
static void prec_clear(void) {
    if (!prec_n) return;
    if (++prec_gen == 0) { memset(prec_tab, 0, sizeof prec_tab); prec_gen = 1; }   /* after 2^32 lists: no old entry may read as new */
    prec_n = 0;
}
/* A 3D frame projects about 750 corners (Dave Mirra, a ride), and its list empties the table. Menus project too but
   send no 3D list: past a quarter of the table it is emptied, which a 3D frame never reaches. */
void gte_prec_tidy(void) { if (prec_n > PREC_SLOTS / 4) prec_clear(); }
void gte_sxy_clear(void) {
    prec_clear();
    if (sxy_n) { memset(sxy_used, 0, sizeof sxy_used); sxy_n = 0; }
    if (near_n) { for (int i = 0; i < NEAR_SLOTS; i++) near_tab[i].used = 0; near_n = 0; }
}
unsigned g_gte_rtp;   /* projections done; the host uses it to tell 3D frames from menus */
static void rtp(int v, int sh, int lm, int last) {
    g_gte_rtp++;
    s64 x = VX(v), y = VY(v), z = VZ(v);
    s64 m1 = ((s64)TR(0) * 4096) + M(0, 0, 0) * x + M(0, 0, 1) * y + M(0, 0, 2) * z;
    s64 m2 = ((s64)TR(1) * 4096) + M(0, 1, 0) * x + M(0, 1, 1) * y + M(0, 1, 2) * z;
    s64 m3 = ((s64)TR(2) * 4096) + M(0, 2, 0) * x + M(0, 2, 1) * y + M(0, 2, 2) * z;
    mac123(m1, m2, m3, sh);
    IR1 = LmB(1, MAC1, lm); IR2 = LmB(2, MAC2, lm);
    /* IR3 flag uses the unshifted value >> 12 */
    s32 m3s = (s32)(A(3, m3) >> 12);
    if (m3s < -0x8000 || m3s > 0x7fff) flag |= 1u << 22;
    { s32 lo = lm ? 0 : -0x8000; IR3 = MAC3 < lo ? lo : MAC3 > 0x7fff ? 0x7fff : MAC3; }
    SZ(0) = SZ(1); SZ(1) = SZ(2); SZ(2) = SZ(3);
    SZ(3) = LmD(A(3, m3) >> 12);
    u32 n = gte_divide(H, (u32)SZ(3));
    s64 px = (s64)n * IR1;
    if (g_ws_kq != 65536) px = (px * g_ws_kq) >> 16;
    s64 sx = F(px + OFX), sy;
    s32 X = LmG(1, sx >> 16);
    sy = F((s64)n * IR2 + OFY);
    s32 Y = LmG(2, sy >> 16);
    int prec_ok = (sx >> 16) == X && (sy >> 16) == Y;   /* vertex precision: the place was not clamped (before near clipping changes X, Y) */
    MAC0 = (s32)sy;
#ifdef GAME_NEAR_CLIP
    int exact = 1;
    if (g_ws_kq != 65536) {   /* near_clip.h: a corner the console gets wrong keeps a 16-bit word, so few corners share one */
        s64 rx = sx >> 16, ry = sy >> 16;
        exact = H < (u32)SZ(3) * 2 && rx == X && ry == Y;
        if (!exact) {
            X = (s32)(rx < -0x8000 ? -0x8000 : rx > 0x7fff ? 0x7fff : rx);
            Y = (s32)(ry < -0x8000 ? -0x8000 : ry > 0x7fff ? 0x7fff : ry);
        }
    }
#endif
    SXY(0) = SXY(1); SXY(1) = SXY(2);
    SXY(2) = (s32)(((u32)X & 0xffff) | ((u32)Y << 16));
    /* vertex precision: the fraction below the whole pixel, unless the divide overflowed or the place was clamped */
    if (g_gte_prec_live && prec_ok && H < (u32)SZ(3) * 2)
        prec_note((u32)SXY(2), (int)((sx >> 13) & 7), (int)((sy >> 13) & 7));
    if (g_ws_kq != 65536) {
        sxy_note((u32)SXY(2));
#ifdef GAME_NEAR_CLIP
        near_note((u32)SXY(2), m1 >> 12, m2 >> 12, m3 >> 12, exact);
#endif
    }
    if (last) {
        s64 dq = F((s64)n * DQA + DQB);
        MAC0 = (s32)dq;
        IR0 = LmH(dq >> 12);
    }
}

static void mvmva(u32 op, int sh, int lm) {
    int mx = (op >> 17) & 3, vv = (op >> 15) & 3, cv = (op >> 13) & 3;
    s64 x, y, z;
    if (vv == 3) { x = (s16)IR1; y = (s16)IR2; z = (s16)IR3; }
    else { x = VX(vv); y = VY(vv); z = VZ(vv); }
    s64 mm[3][3];
    if (mx == 3) {
        s64 r = (s64)(((u32)RGBC & 0xff) << 4);
        mm[0][0] = -r; mm[0][1] = r; mm[0][2] = (s16)IR0;
        mm[1][0] = mm[1][1] = mm[1][2] = M(0, 0, 2);
        mm[2][0] = mm[2][1] = mm[2][2] = M(0, 1, 1);
    } else for (int i = 0; i < 3; i++) for (int j = 0; j < 3; j++) mm[i][j] = M(mx, i, j);
    s64 t[3] = { 0, 0, 0 };
    if (cv == 0) { t[0] = TR(0); t[1] = TR(1); t[2] = TR(2); }
    else if (cv == 1) { t[0] = BK(0); t[1] = BK(1); t[2] = BK(2); }
    else if (cv == 2) { t[0] = FC(0); t[1] = FC(1); t[2] = FC(2); }
    s64 res[3];
    for (int i = 0; i < 3; i++) {
        if (cv == 2) {
            /* hardware bug: far-colour vector only affects flags */
            LmB(i + 1, (s32)(A(i + 1, (t[i] * 4096) + mm[i][0] * x) >> sh), 0);
            res[i] = mm[i][1] * y + mm[i][2] * z;
        } else res[i] = (t[i] * 4096) + mm[i][0] * x + mm[i][1] * y + mm[i][2] * z;
    }
    mac123(res[0], res[1], res[2], sh);
    ir123(lm);
}

/* light matrix * vector, then BK + colour matrix * IR */
static void normal_light(int v, int sh, int lm) {
    s64 x = VX(v), y = VY(v), z = VZ(v);
    mac123(M(1, 0, 0) * x + M(1, 0, 1) * y + M(1, 0, 2) * z,
           M(1, 1, 0) * x + M(1, 1, 1) * y + M(1, 1, 2) * z,
           M(1, 2, 0) * x + M(1, 2, 1) * y + M(1, 2, 2) * z, sh);
    ir123(lm);
}
static void color_matrix(int sh, int lm) {
    s64 a = IR1, b = IR2, cc = IR3;
    mac123(((s64)BK(0) * 4096) + M(2, 0, 0) * a + M(2, 0, 1) * b + M(2, 0, 2) * cc,
           ((s64)BK(1) * 4096) + M(2, 1, 0) * a + M(2, 1, 1) * b + M(2, 1, 2) * cc,
           ((s64)BK(2) * 4096) + M(2, 2, 0) * a + M(2, 2, 1) * b + M(2, 2, 2) * cc, sh);
    ir123(lm);
}
/* interpolate MAC (given as pre-shift 'base' values) towards far colour by IR0 */
static void depth_cue(s64 b1, s64 b2, s64 b3, int sh, int lm) {
    s32 t1 = LmB(1, (s32)(A(1, ((s64)FC(0) * 4096) - b1) >> sh), 0);
    s32 t2 = LmB(2, (s32)(A(2, ((s64)FC(1) * 4096) - b2) >> sh), 0);
    s32 t3 = LmB(3, (s32)(A(3, ((s64)FC(2) * 4096) - b3) >> sh), 0);
    mac123(b1 + (s64)IR0 * t1, b2 + (s64)IR0 * t2, b3 + (s64)IR0 * t3, sh);
    ir123(lm);
    push_color();
}
static void color_mul(int sh, int lm, int cue) {
    s64 r = (u32)RGBC & 0xff, g = ((u32)RGBC >> 8) & 0xff, b = ((u32)RGBC >> 16) & 0xff;
    s64 b1 = (r * IR1) * 16, b2 = (g * IR2) * 16, b3 = (b * IR3) * 16;
    if (cue) { depth_cue(b1, b2, b3, sh, lm); return; }
    mac123(b1, b2, b3, sh); ir123(lm); push_color();
}

void gte_cmd(u32 op) {
    if (!unr_ready) init_unr();
    int sh = (op & (1 << 19)) ? 12 : 0, lm = (op >> 10) & 1;
    flag = 0;
    switch (op & 0x3f) {
    case 0x01: rtp(0, sh, lm, 1); break;
    case 0x30: rtp(0, sh, lm, 0); rtp(1, sh, lm, 0); rtp(2, sh, lm, 1); break;
    case 0x06: {
        s64 x0 = (s16)SXY(0), y0 = SXY(0) >> 16, x1 = (s16)SXY(1), y1 = SXY(1) >> 16, x2 = (s16)SXY(2), y2 = SXY(2) >> 16;
        MAC0 = (s32)F(x0 * y1 + x1 * y2 + x2 * y0 - x0 * y2 - x1 * y0 - x2 * y1);
        if (g_ws_kq != 65536) {   /* near_clip.h: a corner with a wrong screen position: face it by the corners' places */
            NearVtx p[3]; int all = 1, wrong = 0;
            for (int i = 0; i < 3 && all; i++) { all = gte_near_find((u32)SXY(i), &p[i]); if (all && !p[i].exact) wrong = 1; }
            if (all && wrong) {   /* seen from the camera: the sign of p0 . (p1 x p2) is the sign the screen test gives */
                double a = p[0].x, b = p[0].y, cc = p[0].z, dd = p[1].x, e = p[1].y, f = p[1].z, gg = p[2].x, hh = p[2].y, ii = p[2].z;
                double det = a * (e * ii - f * hh) - b * (dd * ii - f * gg) + cc * (dd * hh - e * gg);
                MAC0 = det > 0 ? 1 : det < 0 ? -1 : 0;
            }
        }
        break;
    }
    case 0x0c: {
        s64 d1 = M(0, 0, 0), d2 = M(0, 1, 1), d3 = M(0, 2, 2);
        mac123(d2 * IR3 - d3 * IR2, d3 * IR1 - d1 * IR3, d1 * IR2 - d2 * IR1, sh);
        ir123(lm);
        break;
    }
    case 0x10: case 0x2a: {
        int n = (op & 0x3f) == 0x2a ? 3 : 1;
        for (int i = 0; i < n; i++) {
            u32 col = n == 3 ? (u32)RGB(0) : (u32)RGBC;
            s64 r = col & 0xff, g = (col >> 8) & 0xff, b = (col >> 16) & 0xff;
            depth_cue(r << 16, g << 16, b << 16, sh, lm);
        }
        break;
    }
    case 0x11: depth_cue((s64)IR1 * 4096, (s64)IR2 * 4096, (s64)IR3 * 4096, sh, lm); break;
    case 0x12: mvmva(op, sh, lm); break;
    case 0x13: normal_light(0, sh, lm); color_matrix(sh, lm); color_mul(sh, lm, 1); break;
    case 0x16: for (int v = 0; v < 3; v++) { normal_light(v, sh, lm); color_matrix(sh, lm); color_mul(sh, lm, 1); } break;
    case 0x14: color_matrix(sh, lm); color_mul(sh, lm, 1); break;
    case 0x1b: normal_light(0, sh, lm); color_matrix(sh, lm); color_mul(sh, lm, 0); break;
    case 0x3f: for (int v = 0; v < 3; v++) { normal_light(v, sh, lm); color_matrix(sh, lm); color_mul(sh, lm, 0); } break;
    case 0x1c: color_matrix(sh, lm); color_mul(sh, lm, 0); break;
    case 0x1e: normal_light(0, sh, lm); color_matrix(sh, lm); push_color(); break;
    case 0x20: for (int v = 0; v < 3; v++) { normal_light(v, sh, lm); color_matrix(sh, lm); push_color(); } break;
    case 0x28: mac123((s64)IR1 * IR1, (s64)IR2 * IR2, (s64)IR3 * IR3, sh); ir123(lm); break;
    case 0x29: color_mul(sh, lm, 1); break;
    case 0x2d: { s64 v = F((s64)ZSF3 * (SZ(1) + SZ(2) + SZ(3))); MAC0 = (s32)v; OTZ = LmD(v >> 12); break; }
    case 0x2e: { s64 v = F((s64)ZSF4 * (SZ(0) + SZ(1) + SZ(2) + SZ(3))); MAC0 = (s32)v; OTZ = LmD(v >> 12); break; }
    case 0x3d: mac123((s64)IR0 * IR1, (s64)IR0 * IR2, (s64)IR0 * IR3, sh); ir123(lm); push_color(); break;
    case 0x3e:
        mac123((s64)MAC1 * ((s64)1 << sh) + (s64)IR0 * IR1, (s64)MAC2 * ((s64)1 << sh) + (s64)IR0 * IR2,
               (s64)MAC3 * ((s64)1 << sh) + (s64)IR0 * IR3, sh);
        ir123(lm); push_color(); break;
    default: break;
    }
    if (flag & 0x7f87e000u) flag |= 0x80000000u;
}

static s32 sat5(s32 v) { v >>= 7; return v < 0 ? 0 : v > 0x1f ? 0x1f : v; }

u32 gte_read(int r) {
    switch (r) {
    case 1: case 3: case 5: case 8: case 9: case 10: case 11: return (u32)(s32)(s16)d[r];
    case 7: case 16: case 17: case 18: case 19: return (u16)d[r];
    case 15: return (u32)SXY(2);
    case 28: case 29: return (u32)(sat5(IR1) | (sat5(IR2) << 5) | (sat5(IR3) << 10));
    case 31: {
        s32 v = d[30]; u32 n = 0; u32 x = v < 0 ? ~(u32)v : (u32)v;
        while (n < 32 && !(x & 0x80000000u)) { n++; x <<= 1; }
        return n;
    }
    default: return (u32)d[r];
    }
}
void gte_write(int r, u32 v) {
    switch (r) {
    case 15: SXY(0) = SXY(1); SXY(1) = SXY(2); SXY(2) = (s32)v; break;
    case 28: d[28] = v & 0x7fff; IR1 = (v & 0x1f) << 7; IR2 = ((v >> 5) & 0x1f) << 7; IR3 = ((v >> 10) & 0x1f) << 7; break;
    case 29: case 31: break;
    default: d[r] = (s32)v;
    }
}
u32 gte_readc(int r) {
    if (r == 31) return flag;
    if (r == 4 || r == 12 || r == 20 || r == 26 || r == 27 || r == 29 || r == 30) return (u32)(s32)(s16)c[r];
    return (u32)c[r];
}
void gte_writec(int r, u32 v) {
    if (r == 31) { flag = v & 0x7ffff000u; if (flag & 0x7f87e000u) flag |= 0x80000000u; return; }
    c[r] = (s32)v;
}
