/* Widescreen near clipping, shared by gte.c (which records), gpu.c (which clips) and the game patches (host_common.c).

   The console cannot cut a polygon where it crosses the plane just in front of the camera. A corner close to the
   camera, or behind it, is projected with the divide saturated (as if it were at half the projection distance) and
   its screen position clamped to +-1024, so the polygon comes out misshapen; the games drop such polygons when all
   their corners are that close. At 4:3 all of this happens outside the picture. A wider view brings it into the
   picture: a wall beside the camera shows a gap or a wrong shape at the sides.

   So, with widescreen on only:
   - gte.c keeps, for every corner it projects, where it is relative to the camera and how it was projected, looked up
     by the screen position it gave (the word the game later hands to the GPU). Corners that the console would get
     wrong (too close, or off the +-1024 range) are marked, and their screen words are left unclamped (to 16 bits) so
     that different corners rarely share a word.
   - The facing test (NCLIP) of a triangle with such a corner is worked out from the corners' places in front of the
     camera instead of their wrong screen positions.
   - gpu.c cuts a polygon with such a corner at a plane just in front of the camera, projects the corners again with
     the full divide, and draws what is left.
   The games' own test that drops a polygon whose corners are all close to the camera stays: it hides what the camera
   is inside or right behind (a bush, a crate), and letting those through covered the picture.
   With widescreen off none of it runs, and the picture is the console's. */
#ifndef NEAR_CLIP_H
#define NEAR_CLIP_H
#include "psx.h"

typedef struct {
    s32 x, y, z;       /* the corner relative to the camera, in the GTE's units (rotation and translation applied) */
    s32 ofx, ofy;      /* the projection: screen offset (16.16), distance, squeeze (16.16) */
    s32 h, kq;
    int exact;         /* 1 = the console got its screen position right; 0 = it must be projected again */
    int ymode;         /* 0 = the word is the GTE's own; 1 = the game halved y on the way (GAME_VERTEX_Y_*) */
    s32 sx, sy;        /* the screen position the GTE gave, before the console's clamp to +-1024 */
} NearVtx;

#define NEAR_Z 8        /* the cutting plane: distance in front of the camera, GTE units */

/* The corner whose screen word the game passed on, or 0 when it is not known (not projected since the last 3D list,
   or two different corners gave the same word). The top two bits of each half may be the game's flags (the console
   keeps 11 bits of each, so they never reach the screen); a half is also read with them taken off. */
int gte_near_find(u32 word, NearVtx *out);
/* Its screen position, worked out from its place in front of the camera (x in 16.16 for the quarter pixels; y whole,
   with the game's halving applied for ymode 1). */
void near_project(const NearVtx *v, s32 x, s32 y, s32 z, s64 *sx16, s32 *sy);
/* 1 when near clipping is on (widescreen in a 3D scene). */
int near_clip_on(void);
#endif
