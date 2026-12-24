/* The size of the graphics card's picture against the console's, kept as two fractions, one per axis: with scale = match the
   picture is drawn at exactly the size it has in the window, which is rarely a whole multiple of the console's (240 lines in
   1080 is 4.5) and, in widescreen, not the same one across and down.
   Console pixel c starts at picture pixel ceil(c * n / d). Every box edge, drawing area and display box goes through that, so
   boxes that touch on the console touch in the picture; it is also where a triangle whose corner is at c starts. A box d console
   pixels long that does not wrap is exactly n picture pixels long. With d = 1 all of it is plain multiplication. */
#ifndef PIC_SCALE_H
#define PIC_SCALE_H
typedef struct { int xn, xd, yn, yd; } PicScale;

static inline PicScale pic_whole(int s) { PicScale p = { s, 1, s, 1 }; return p; }
static inline int pic_is_whole(PicScale p) { return p.xd == 1 && p.yd == 1 && p.xn == p.yn; }
static inline int pic_same(PicScale a, PicScale b) { return a.xn == b.xn && a.xd == b.xd && a.yn == b.yn && a.yd == b.yd; }
static inline int pic_at(int c, int n, int d) { return (int)(((long long)c * n + d - 1) / d); }   /* c >= 0 */
static inline int pic_x(PicScale p, int x) { return pic_at(x, p.xn, p.xd); }
static inline int pic_y(PicScale p, int y) { return pic_at(y, p.yn, p.yd); }
/* n / d in lowest terms, held to max / size when size console pixels would be more than max picture pixels */
static inline void pic_ratio(int n, int d, int size, int max, int *on, int *od) {
    if ((long long)size * n > (long long)max * d) { n = max; d = size; }
    int a = n, b = d;
    while (b) { int t = a % b; a = b; b = t; }
    *on = n / a; *od = d / a;
}
/* The picture that shows a cw x ch console picture at w x h, all of vram no wider or taller than max. xn = 0: none (it would
   be smaller than the console's own). */
static inline PicScale pic_fit(int w, int h, int cw, int ch, int max) {
    PicScale p = { 0, 1, 0, 1 };
    if (cw <= 0 || ch <= 0 || w < cw || h < ch || max < 1024) return p;
    pic_ratio(w, cw, 1024, max, &p.xn, &p.xd);
    pic_ratio(h, ch, 512, max, &p.yn, &p.yd);
    return p;
}
/* The display box wraps around the edges of vram: one axis of it as the one or two runs that do not wrap, in picture pixels.
   out[i] = { first pixel in the picture, offset inside the box, length }; *len = the length of the whole box. */
static inline int pic_runs(int s, int n, int size, int num, int den, int out[2][3], int *len) {
    s &= size - 1;
    if (n > size) n = size;
    int first = n < size - s ? n : size - s;
    out[0][0] = pic_at(s, num, den); out[0][1] = 0; out[0][2] = pic_at(s + first, num, den) - out[0][0];
    *len = out[0][2];
    if (first == n) return 1;
    out[1][0] = 0; out[1][1] = *len; out[1][2] = pic_at(n - first, num, den);
    *len += out[1][2];
    return 2;
}
/* the picture size of a console-pixel display box: what r_read fills and the presenter copies */
static inline void pic_box(PicScale p, int x, int y, int w, int h, int *pw, int *ph) {
    int r[2][3];
    pic_runs(x, w, 1024, p.xn, p.xd, r, pw);
    pic_runs(y, h, 512, p.yn, p.yd, r, ph);
}
#endif
