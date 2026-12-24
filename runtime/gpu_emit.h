/* The vertices of one primitive for the GPU hi-res renderers (gpu_gl.c and gpu_vk.c): the same GlsVert layout, the same positions
   (vram pixels times the scale, see pic_scale.h; triangle corners half a pixel in), the same flags for the fragment shader. Included by both files.
   gv_emit appends to a GpuVerts; when it cannot grow the array it sets fail and appends nothing more, so the caller drops the whole
   run instead of drawing a half-built triangle. */
#ifndef GPU_EMIT_H
#define GPU_EMIT_H
#include <stdlib.h>
#include "gpu_gl.h"
#include "gl_stream.h"

#define GV_MAX_VERTS 24   /* the most vertices gv_emit adds for one primitive: four pieces of a wrapped box, two triangles each */
typedef struct { GlsVert *v; int n, cap, fail; } GpuVerts;

static inline void gv_vert(GpuVerts *g, const GPrim *p, int flags, float px, float py, float r, float gr, float b, float u, float v) {
    if (g->fail) return;
    if (g->n == g->cap) {
        GlsVert *nb = realloc(g->v, sizeof *g->v * (size_t)(g->cap ? g->cap * 2 : 4096));
        if (!nb) { g->fail = 1; return; }
        g->v = nb; g->cap = g->cap ? g->cap * 2 : 4096;
    }
    GlsVert *o = &g->v[g->n++];
    o->x = px; o->y = py;
    o->c[0] = r / 255.0f; o->c[1] = gr / 255.0f; o->c[2] = b / 255.0f;
    o->t0[0] = u; o->t0[1] = v; o->t0[2] = (float)p->tx; o->t0[3] = (float)p->ty;
    o->t1[0] = (float)p->cx; o->t1[1] = (float)p->cy; o->t1[2] = (float)p->depth; o->t1[3] = (float)flags;
    for (int i = 0; i < 4; i++) o->t2[i] = (float)p->tw[i];
}
static inline void gv_quad(GpuVerts *g, const GPrim *p, int flags, float x0, float y0, float x1, float y1, float r, float gr, float b,
                    float ul, float vt, float ur, float vb) {
    gv_vert(g, p, flags, x0, y0, r, gr, b, ul, vt); gv_vert(g, p, flags, x1, y0, r, gr, b, ur, vt); gv_vert(g, p, flags, x1, y1, r, gr, b, ur, vb);
    gv_vert(g, p, flags, x0, y0, r, gr, b, ul, vt); gv_vert(g, p, flags, x1, y1, r, gr, b, ur, vb); gv_vert(g, p, flags, x0, y1, r, gr, b, ul, vb);
}
static inline int gv_flags(const GPrim *p) {
    return (p->textured || p->kind == GK_BLIT ? 1 : 0) | (p->raw ? 2 : 0) | (p->dither ? 4 : 0) | (p->kind == GK_BLIT ? 8 : 0);
}
/* a box in vram wraps around the edges: up to four pieces */
static inline void gv_pieces(int x, int y, int w, int h, int out[4][4], int *n) {
    int xs[2][2], ys[2][2], nx = 0, ny = 0;
    x &= 1023; y &= 511;
    xs[nx][0] = x; xs[nx][1] = w > 1024 - x ? 1024 - x : w; nx++;
    if (w > 1024 - x) { xs[nx][0] = 0; xs[nx][1] = w - (1024 - x); nx++; }
    ys[ny][0] = y; ys[ny][1] = h > 512 - y ? 512 - y : h; ny++;
    if (h > 512 - y) { ys[ny][0] = 0; ys[ny][1] = h - (512 - y); ny++; }
    *n = 0;
    for (int j = 0; j < ny; j++) for (int i = 0; i < nx; i++) {
        out[*n][0] = xs[i][0]; out[*n][1] = ys[j][0]; out[*n][2] = xs[i][1]; out[*n][3] = ys[j][1]; (*n)++;
    }
}
/* a box edge in the picture; the box of a rectangle can start left of or above vram (its drawing area cuts it there) */
static inline float gv_edge(int c, int n, int d) { return (float)(c >= 0 ? pic_at(c, n, d) : -(int)((long long)-c * n / d)); }
/* The texel coordinate, in vram pixels, at a picture edge, for an upload: a picture pixel must show the console pixel that pic_at puts
   there, so the pixel's own corner is looked up, moved in by half of the smallest step between corners. With d = 1 this is e / n.
   The shader adds 0.002 before it rounds down; at an odd window size that is more than the step, so it is taken off again here. */
static inline float gv_texel(float e, int n, int d) { return (float)(((double)e - 0.5) * d / n + 0.5 / n - (d > 1 ? 0.002 : 0.0)); }
static inline void gv_emit(GpuVerts *g, const GPrim *p, PicScale s) {
    const double sx = (double)s.xn / s.xd, sy = (double)s.yn / s.yd;
#define GX(c) gv_edge(c, s.xn, s.xd)
#define GY(c) gv_edge(c, s.yn, s.yd)
    int fl = gv_flags(p);
    switch (p->kind) {
    case GK_TRI:
        for (int i = 0; i < 3; i++)   /* the picture is sampled at pixel corners, so corners sit half a pixel in */
            gv_vert(g, p, fl, (float)((p->vx[i] + p->vfx[i] * 0.125) * sx + 0.5), (float)((p->vy[i] + p->vfy[i] * 0.125) * sy + 0.5), (float)p->vr[i], (float)p->vg[i], (float)p->vb[i], (float)p->vu[i], (float)p->vv[i]);
        break;
    case GK_RECT: {
        float ul = (float)p->u0, vt = (float)p->v0, ur, vb;
        if (p->flipx) ul += 1.0f - 0.004f;
        if (p->flipy) vt += 1.0f - 0.004f;
        ur = p->flipx ? ul - (float)p->w : ul + (float)p->w;
        vb = p->flipy ? vt - (float)p->h : vt + (float)p->h;
        gv_quad(g, p, fl, GX(p->x), GY(p->y), GX(p->x + p->w), GY(p->y + p->h), (float)p->r, (float)p->g, (float)p->b, ul, vt, ur, vb);
        break;
    }
    case GK_PIX: case GK_FILL: {
        int pc[4][4], n;
        gv_pieces(p->x, p->y, p->w, p->h, pc, &n);
        float r = (float)((p->col & 31) * 8), gr = (float)(((p->col >> 5) & 31) * 8), b = (float)(((p->col >> 10) & 31) * 8);
        for (int i = 0; i < n; i++) gv_quad(g, p, fl, GX(pc[i][0]), GY(pc[i][1]), GX(pc[i][0] + pc[i][2]), GY(pc[i][1] + pc[i][3]), r, gr, b, 0, 0, 0, 0);
        break;
    }
    case GK_BLIT: {
        int pc[4][4], n;
        gv_pieces(p->x, p->y, p->w, p->h, pc, &n);
        for (int i = 0; i < n; i++) {
            float x0 = GX(pc[i][0]), y0 = GY(pc[i][1]), x1 = GX(pc[i][0] + pc[i][2]), y1 = GY(pc[i][1] + pc[i][3]);
            gv_quad(g, p, fl, x0, y0, x1, y1, 255, 255, 255,
                    gv_texel(x0, s.xn, s.xd), gv_texel(y0, s.yn, s.yd), gv_texel(x1, s.xn, s.xd), gv_texel(y1, s.yn, s.yd));
        }
        break;
    }
    }
#undef GX
#undef GY
}
#endif
