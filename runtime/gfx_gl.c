/* The OpenGL backend: the window picture (the CPU picture or the one the GPU renderer made, the sharp and smooth filter, FSR)
   and the GPU hi-res renderer of gpu_gl.c, behind the interface of gfx.h. This is the code that used to live in host_common.c. */
#ifdef DM_SDL
#include <SDL_opengl.h>
#else
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <GL/gl.h>
#endif
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include "hw.h"
#include "host.h"
#include "gfx.h"
#include "gpu_gl.h"
#include "gl_stream.h"
#ifndef APIENTRY
#define APIENTRY
#endif

static int gl_tw, gl_th; static GLuint gl_tex;
static GLuint src_tex;   /* what the window passes read this frame: gl_tex, or FXAA's output */

/* The picture is drawn as one textured quad so the graphics card does the
   enlarging (and the smooth filter). Without OpenGL the platform stretches it. */

/* The two shaders below are ported from AMD FidelityFX Super Resolution 1.0 (ffx_fsr1.h):

   Copyright (c) 2021 Advanced Micro Devices, Inc. All rights reserved.
   Permission is hereby granted, free of charge, to any person obtaining a copy of this software and
   associated documentation files (the "Software"), to deal in the Software without restriction, including
   without limitation the rights to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
   copies of the Software, and to permit persons to whom the Software is furnished to do so, subject to the
   following conditions: The above copyright notice and this permission notice shall be included in all
   copies or substantial portions of the Software. THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF
   ANY KIND, EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY, FITNESS
   FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE
   LIABLE FOR ANY CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE,
   ARISING FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.
*/
/* FSR 1 (AMD FidelityFX Super Resolution, MIT licence): EASU upscales the picture to
   the size it will have on screen, then RCAS sharpens it. Both are fragment shaders;
   the FBO entry points are looked up at run time, and if anything is missing
   the plain path is used. */
#ifndef GL_FRAMEBUFFER
#define GL_FRAMEBUFFER 0x8D40
#endif
#ifndef GL_COLOR_ATTACHMENT0
#define GL_COLOR_ATTACHMENT0 0x8CE0
#endif
#ifndef GL_FRAMEBUFFER_COMPLETE
#define GL_FRAMEBUFFER_COMPLETE 0x8CD5
#endif
typedef void (APIENTRY *fn_u_i)(GLuint);
typedef GLint (APIENTRY *fn_uloc)(GLuint, const char *);
typedef void (APIENTRY *fn_uni1i)(GLint, GLint);
typedef void (APIENTRY *fn_uni1f)(GLint, GLfloat);
typedef void (APIENTRY *fn_uni2f)(GLint, GLfloat, GLfloat);
typedef void (APIENTRY *fn_genfb)(GLsizei, GLuint *);
typedef void (APIENTRY *fn_bindfb)(GLenum, GLuint);
typedef void (APIENTRY *fn_fbtex)(GLenum, GLenum, GLenum, GLuint, GLint);
typedef GLenum (APIENTRY *fn_checkfb)(GLenum);
static fn_u_i p_UseProgram;
static fn_uloc p_GetUniformLocation; static fn_uni1i p_Uniform1i; static fn_uni1f p_Uniform1f;
static fn_uni2f p_Uniform2f; static fn_genfb p_GenFramebuffers; static fn_bindfb p_BindFramebuffer; static fn_fbtex p_FramebufferTexture2D;
static fn_checkfb p_CheckFramebufferStatus;
static GLuint fsr_easu, fsr_rcas, fsr_fbo, fsr_tex; static int fsr_state, fsr_tw, fsr_th;   /* state: 0 untried, 1 ready, -1 unavailable */

static const char *const easu_src =
"#version 330 core\n"
"uniform sampler2D tex; uniform vec2 inSize; uniform vec2 outSize; out vec4 fragColor;\n"
"vec3 fetch(vec2 t) { return texture(tex, (t + 0.5) / inSize).rgb; }\n"
"float lum(vec3 c) { return c.b * 0.5 + (c.r * 0.5 + c.g); }\n"
"void setf(inout vec2 dir, inout float len, vec2 pp, float w, float lA, float lB, float lC, float lD, float lE) {\n"
"  float dc = lD - lC, cb = lC - lB;\n"
"  float lenX = 1.0 / max(max(abs(dc), abs(cb)), 1e-6);\n"
"  float dirX = lD - lB;\n"
"  dir.x += dirX * w;\n"
"  lenX = clamp(abs(dirX) * lenX, 0.0, 1.0); lenX *= lenX; len += lenX * w;\n"
"  float ec = lE - lC, ca = lC - lA;\n"
"  float lenY = 1.0 / max(max(abs(ec), abs(ca)), 1e-6);\n"
"  float dirY = lE - lA;\n"
"  dir.y += dirY * w;\n"
"  lenY = clamp(abs(dirY) * lenY, 0.0, 1.0); lenY *= lenY; len += lenY * w;\n"
"}\n"
"void tap(inout vec3 aC, inout float aW, vec2 off, vec2 dir, vec2 len, float lob, float clp, vec3 c) {\n"
"  vec2 v = vec2(off.x * dir.x + off.y * dir.y, off.x * -dir.y + off.y * dir.x);\n"
"  v *= len;\n"
"  float d2 = min(v.x * v.x + v.y * v.y, clp);\n"
"  float wB = 2.0 / 5.0 * d2 - 1.0, wA = lob * d2 - 1.0;\n"
"  wB *= wB; wA *= wA;\n"
"  wB = 25.0 / 16.0 * wB - (25.0 / 16.0 - 1.0);\n"
"  float w = wB * wA;\n"
"  aC += c * w; aW += w;\n"
"}\n"
"void main() {\n"
"  vec2 ip = vec2(floor(gl_FragCoord.x), outSize.y - 1.0 - floor(gl_FragCoord.y));\n"
"  vec2 sc = inSize / outSize;\n"
"  vec2 pp = ip * sc + (0.5 * sc - 0.5);\n"
"  vec2 fp = floor(pp); pp -= fp;\n"
"  vec3 b = fetch(fp + vec2(0.,-1.)), c = fetch(fp + vec2(1.,-1.));\n"
"  vec3 e = fetch(fp + vec2(-1.,0.)), f = fetch(fp), g = fetch(fp + vec2(1.,0.)), h = fetch(fp + vec2(2.,0.));\n"
"  vec3 i = fetch(fp + vec2(-1.,1.)), j = fetch(fp + vec2(0.,1.)), k = fetch(fp + vec2(1.,1.)), l = fetch(fp + vec2(2.,1.));\n"
"  vec3 n = fetch(fp + vec2(0.,2.)), o = fetch(fp + vec2(1.,2.));\n"
"  float bL = lum(b), cL = lum(c), eL = lum(e), fL = lum(f), gL = lum(g), hL = lum(h), iL = lum(i), jL = lum(j), kL = lum(k), lL = lum(l), nL = lum(n), oL = lum(o);\n"
"  vec2 dir = vec2(0.0); float len = 0.0;\n"
"  setf(dir, len, pp, (1.0 - pp.x) * (1.0 - pp.y), bL, eL, fL, gL, jL);\n"
"  setf(dir, len, pp, pp.x * (1.0 - pp.y), cL, fL, gL, hL, kL);\n"
"  setf(dir, len, pp, (1.0 - pp.x) * pp.y, fL, iL, jL, kL, nL);\n"
"  setf(dir, len, pp, pp.x * pp.y, gL, jL, kL, lL, oL);\n"
"  vec2 dir2 = dir * dir;\n"
"  float dirR = dir2.x + dir2.y;\n"
"  bool zro = dirR < 1.0 / 32768.0;\n"
"  dirR = inversesqrt(max(dirR, 1e-9));\n"
"  dirR = zro ? 1.0 : dirR;\n"
"  dir.x = zro ? 1.0 : dir.x;\n"
"  dir *= dirR;\n"
"  len = len * 0.5; len *= len;\n"
"  float stretch = (dir.x * dir.x + dir.y * dir.y) / max(abs(dir.x), abs(dir.y));\n"
"  vec2 len2 = vec2(1.0 + (stretch - 1.0) * len, 1.0 - 0.5 * len);\n"
"  float lob = 0.5 + ((1.0 / 4.0 - 0.04) - 0.5) * len;\n"
"  float clp = 1.0 / lob;\n"
"  vec3 min4 = min(min(f, g), min(j, k)), max4 = max(max(f, g), max(j, k));\n"
"  vec3 aC = vec3(0.0); float aW = 0.0;\n"
"  tap(aC, aW, vec2( 0.,-1.) - pp, dir, len2, lob, clp, b);\n"
"  tap(aC, aW, vec2( 1.,-1.) - pp, dir, len2, lob, clp, c);\n"
"  tap(aC, aW, vec2(-1., 1.) - pp, dir, len2, lob, clp, i);\n"
"  tap(aC, aW, vec2( 0., 1.) - pp, dir, len2, lob, clp, j);\n"
"  tap(aC, aW, vec2( 0., 0.) - pp, dir, len2, lob, clp, f);\n"
"  tap(aC, aW, vec2(-1., 0.) - pp, dir, len2, lob, clp, e);\n"
"  tap(aC, aW, vec2( 1., 1.) - pp, dir, len2, lob, clp, k);\n"
"  tap(aC, aW, vec2( 2., 1.) - pp, dir, len2, lob, clp, l);\n"
"  tap(aC, aW, vec2( 2., 0.) - pp, dir, len2, lob, clp, h);\n"
"  tap(aC, aW, vec2( 1., 0.) - pp, dir, len2, lob, clp, g);\n"
"  tap(aC, aW, vec2( 1., 2.) - pp, dir, len2, lob, clp, o);\n"
"  tap(aC, aW, vec2( 0., 2.) - pp, dir, len2, lob, clp, n);\n"
"  fragColor = vec4(min(max4, max(min4, aC / aW)), 1.0);\n"
"}\n";

static const char *const rcas_src =
"#version 330 core\n"
"uniform sampler2D tex; uniform vec2 texSize; uniform vec2 origin; uniform float con; out vec4 fragColor;\n"
"vec3 ld(vec2 p) { return texture(tex, (p + 0.5) / texSize).rgb; }\n"
"void main() {\n"
"  vec2 sp = floor(gl_FragCoord.xy - origin);\n"
"  vec3 b = ld(sp + vec2(0., -1.)), d = ld(sp + vec2(-1., 0.)), e = ld(sp), f = ld(sp + vec2(1., 0.)), h = ld(sp + vec2(0., 1.));\n"
"  vec3 mn4 = min(min(b, d), min(f, h)), mx4 = max(max(b, d), max(f, h));\n"
"  vec3 hitMin = min(mn4, e) / (4.0 * max(mx4, 1e-5));\n"
"  vec3 hitMax = (1.0 - max(mx4, e)) / min(4.0 * mn4 - 4.0, -1e-5);\n"
"  vec3 lobe3 = max(-hitMin, hitMax);\n"
"  float lobe = max(-0.1875, min(max(max(lobe3.r, lobe3.g), lobe3.b), 0.0)) * con;\n"
"  float rcpL = 1.0 / (4.0 * lobe + 1.0);\n"
"  fragColor = vec4(clamp((lobe * (b + d + h + f) + e) * rcpL, 0.0, 1.0), 1.0);\n"
"}\n";

static int fsr_init(void) {
#define LOADGL(var, nm) (var = plat_gl_proc(nm))
    int ok = LOADGL(p_UseProgram, "glUseProgram") && LOADGL(p_GetUniformLocation, "glGetUniformLocation") && LOADGL(p_Uniform1i, "glUniform1i")
          && LOADGL(p_Uniform1f, "glUniform1f") && LOADGL(p_Uniform2f, "glUniform2f")
          && LOADGL(p_GenFramebuffers, "glGenFramebuffers") && LOADGL(p_BindFramebuffer, "glBindFramebuffer")
          && LOADGL(p_FramebufferTexture2D, "glFramebufferTexture2D") && LOADGL(p_CheckFramebufferStatus, "glCheckFramebufferStatus");
    if (ok) {
        fsr_easu = gls_program(gls_vs_plain, easu_src, "FSR EASU"); fsr_rcas = gls_program(gls_vs_plain, rcas_src, "FSR RCAS");
        ok = fsr_easu && fsr_rcas;
    }
    if (!ok) { fprintf(stderr, "[video] FSR is not available on this graphics driver; using the plain picture\n"); return -1; }
    p_GenFramebuffers(1, &fsr_fbo);
    glGenTextures(1, &fsr_tex);
    return 1;
}
/* Both passes; returns 0 if the picture should be drawn the plain way. */
static int fsr_present(const GfxFrame *f) {
    int cw = f->cw, ch = f->ch, w = f->w, h = f->h, fb_w = f->fb_w, fb_h = f->fb_h;
    if (fsr_state == 0) fsr_state = fsr_init();
    if (fsr_state < 0 || w <= fb_w || h <= fb_h) return 0;
    if (w != fsr_tw || h != fsr_th) {
        glBindTexture(GL_TEXTURE_2D, fsr_tex);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGB, w, h, 0, GL_RGB, GL_UNSIGNED_BYTE, NULL);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, 0x812F); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, 0x812F);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        p_BindFramebuffer(GL_FRAMEBUFFER, fsr_fbo);
        p_FramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, fsr_tex, 0);
        GLenum st = p_CheckFramebufferStatus(GL_FRAMEBUFFER);
        p_BindFramebuffer(GL_FRAMEBUFFER, 0);
        if (st != GL_FRAMEBUFFER_COMPLETE) { fprintf(stderr, "[video] FSR render target is not usable; using the plain picture\n"); fsr_state = -1; glBindTexture(GL_TEXTURE_2D, src_tex); return 0; }
        fsr_tw = w; fsr_th = h;
    }
    /* pass 1: EASU, input picture (after FXAA if it is on) -> w x h target */
    glBindTexture(GL_TEXTURE_2D, src_tex);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    p_BindFramebuffer(GL_FRAMEBUFFER, fsr_fbo);
    glViewport(0, 0, w, h);
    p_UseProgram(fsr_easu);
    p_Uniform1i(p_GetUniformLocation(fsr_easu, "tex"), 0);
    p_Uniform2f(p_GetUniformLocation(fsr_easu, "inSize"), (float)fb_w, (float)fb_h);
    p_Uniform2f(p_GetUniformLocation(fsr_easu, "outSize"), (float)w, (float)h);
    gls_quad(-1, 1, 1, -1, 0, 0, 1, 1);
    p_BindFramebuffer(GL_FRAMEBUFFER, 0);
    /* pass 2: RCAS, target -> window */
    int ox = (cw - w) / 2, oy = (ch - h) / 2;
    glBindTexture(GL_TEXTURE_2D, fsr_tex);
    glViewport(ox, oy, w, h);
    p_UseProgram(fsr_rcas);
    p_Uniform1i(p_GetUniformLocation(fsr_rcas, "tex"), 0);
    p_Uniform2f(p_GetUniformLocation(fsr_rcas, "texSize"), (float)w, (float)h);
    p_Uniform2f(p_GetUniformLocation(fsr_rcas, "origin"), (float)ox, (float)oy);
    p_Uniform1f(p_GetUniformLocation(fsr_rcas, "con"), (float)exp2(-(1.0 - f->fsr_sharp / 100.0) * 2.0));
    gls_quad(-1, 1, 1, -1, 0, 0, 1, 1);
    p_UseProgram(0);
    glBindTexture(GL_TEXTURE_2D, gl_tex);
    return 1;
}
/* Sharp bilinear: the picture as if first enlarged k times with the nearest filter (k the whole number of times it fits, per
   axis), then smoothly to the window. Pixels stay sharp and all the same size; only the last step blends, at their edges.
   The shader samples the source once with the linear filter at the point that gives that result. +0.5 keeps the
   divisions away from whole numbers, where a GPU's rounding could pick the wrong pixel. */
static const char *const sbl_src =
"#version 330 core\n"
"in vec2 uv; uniform sampler2D tex; uniform vec2 inSize; uniform vec2 k; out vec4 fragColor;\n"
"void main() {\n"
"  vec2 p = uv * inSize * k - 0.5;\n"
"  vec2 i = floor(p), f = p - i;\n"
"  vec2 s0 = floor((i + 0.5) / k), s1 = floor((i + 1.5) / k);\n"
"  fragColor = texture(tex, (s0 + 0.5 + (s1 - s0) * f) / inSize);\n"
"}\n";
static GLuint sbl_prog; static int sbl_state;   /* 0 untried, 1 ready, -1 unavailable */
static int sbl_use(int fb_w, int fb_h, int w, int h) {   /* 1: the program is bound with its uniforms; 0: draw plain smooth */
    if (sbl_state == 0) {
        sbl_state = -1;
        if (LOADGL(p_UseProgram, "glUseProgram") && LOADGL(p_GetUniformLocation, "glGetUniformLocation") && LOADGL(p_Uniform1i, "glUniform1i")
            && LOADGL(p_Uniform2f, "glUniform2f") && (sbl_prog = gls_program(gls_vs_plain, sbl_src, "sharp bilinear"))) sbl_state = 1;
        else fprintf(stderr, "[video] sharp bilinear is not available on this graphics driver; using smooth\n");
    }
    if (sbl_state < 0) return 0;
    int kx = fb_w > 0 && w >= fb_w ? w / fb_w : 1, ky = fb_h > 0 && h >= fb_h ? h / fb_h : 1;
    p_UseProgram(sbl_prog);
    p_Uniform1i(p_GetUniformLocation(sbl_prog, "tex"), 0);
    p_Uniform2f(p_GetUniformLocation(sbl_prog, "inSize"), (float)fb_w, (float)fb_h);
    p_Uniform2f(p_GetUniformLocation(sbl_prog, "k"), (float)kx, (float)ky);
    return 1;
}
/* FXAA (antialias = fxaa): fast approximate anti-aliasing after Timothy Lottes' FXAA, one pass at the picture's own
   size into fx_tex; the filters and FSR then read fx_tex instead of gl_tex (src_tex). The same shader for Vulkan is
   runtime/shaders/fxaa.frag. The edge's direction comes from the four diagonal neighbours' brightness; two or four
   samples along it are blended, and the wider blend is kept only if it stays inside the neighbours' range. */
static const char *const fxaa_src =
"#version 330 core\n"
"in vec2 uv; uniform sampler2D tex; uniform vec2 inSize; out vec4 fragColor;\n"
"float luma(vec3 c) { return dot(c, vec3(0.299, 0.587, 0.114)); }\n"
"void main() {\n"
"  vec2 px = 1.0 / inSize;\n"
"  vec3 cNW = texture(tex, uv + vec2(-1.0, -1.0) * px).rgb, cNE = texture(tex, uv + vec2(1.0, -1.0) * px).rgb;\n"
"  vec3 cSW = texture(tex, uv + vec2(-1.0, 1.0) * px).rgb, cSE = texture(tex, uv + vec2(1.0, 1.0) * px).rgb;\n"
"  vec3 cM = texture(tex, uv).rgb;\n"
"  float lNW = luma(cNW), lNE = luma(cNE), lSW = luma(cSW), lSE = luma(cSE), lM = luma(cM);\n"
"  float lMin = min(lM, min(min(lNW, lNE), min(lSW, lSE))), lMax = max(lM, max(max(lNW, lNE), max(lSW, lSE)));\n"
"  vec2 dir = vec2(-((lNW + lNE) - (lSW + lSE)), (lNW + lSW) - (lNE + lSE));\n"
"  float reduce = max((lNW + lNE + lSW + lSE) * (0.25 / 8.0), 1.0 / 128.0);\n"
"  float rcpMin = 1.0 / (min(abs(dir.x), abs(dir.y)) + reduce);\n"
"  dir = clamp(dir * rcpMin, vec2(-8.0), vec2(8.0)) * px;\n"
"  vec3 a = 0.5 * (texture(tex, uv + dir * (1.0 / 3.0 - 0.5)).rgb + texture(tex, uv + dir * (2.0 / 3.0 - 0.5)).rgb);\n"
"  vec3 b = a * 0.5 + 0.25 * (texture(tex, uv - dir * 0.5).rgb + texture(tex, uv + dir * 0.5).rgb);\n"
"  float lB = luma(b);\n"
"  fragColor = vec4((lB < lMin || lB > lMax) ? a : b, 1.0);\n"
"}\n";
static GLuint fx_prog, fx_fbo, fx_tex; static int fx_state, fx_tw, fx_th;   /* state: 0 untried, 1 ready, -1 unavailable */
static int fxaa_pass(int fb_w, int fb_h) {   /* 1: fx_tex holds the picture with FXAA and is bound; 0: use the picture as it is */
    if (fx_state == 0) {
        fx_state = -1;
        if (LOADGL(p_UseProgram, "glUseProgram") && LOADGL(p_GetUniformLocation, "glGetUniformLocation") && LOADGL(p_Uniform1i, "glUniform1i")
            && LOADGL(p_Uniform2f, "glUniform2f") && LOADGL(p_GenFramebuffers, "glGenFramebuffers") && LOADGL(p_BindFramebuffer, "glBindFramebuffer")
            && LOADGL(p_FramebufferTexture2D, "glFramebufferTexture2D") && LOADGL(p_CheckFramebufferStatus, "glCheckFramebufferStatus")
            && (fx_prog = gls_program(gls_vs_plain, fxaa_src, "FXAA"))) {
            p_GenFramebuffers(1, &fx_fbo); glGenTextures(1, &fx_tex); fx_state = 1;
        } else fprintf(stderr, "[video] FXAA is not available on this graphics driver; the picture is shown without it\n");
    }
    if (fx_state < 0) return 0;
    if (fb_w != fx_tw || fb_h != fx_th) {
        glBindTexture(GL_TEXTURE_2D, fx_tex);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGB, fb_w, fb_h, 0, GL_RGB, GL_UNSIGNED_BYTE, NULL);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, 0x812F); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, 0x812F);
        p_BindFramebuffer(GL_FRAMEBUFFER, fx_fbo);
        p_FramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, fx_tex, 0);
        GLenum st = p_CheckFramebufferStatus(GL_FRAMEBUFFER);
        p_BindFramebuffer(GL_FRAMEBUFFER, 0);
        glBindTexture(GL_TEXTURE_2D, gl_tex);
        if (st != GL_FRAMEBUFFER_COMPLETE) { fprintf(stderr, "[video] FXAA render target is not usable; the picture is shown without it\n"); fx_state = -1; return 0; }
        fx_tw = fb_w; fx_th = fb_h;
    }
    glBindTexture(GL_TEXTURE_2D, gl_tex);   /* the samples between pixels need the linear filter */
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    p_BindFramebuffer(GL_FRAMEBUFFER, fx_fbo);
    glViewport(0, 0, fb_w, fb_h);
    p_UseProgram(fx_prog);
    p_Uniform1i(p_GetUniformLocation(fx_prog, "tex"), 0);
    p_Uniform2f(p_GetUniformLocation(fx_prog, "inSize"), (float)fb_w, (float)fb_h);
    gls_quad(-1, 1, 1, -1, 0, 1, 1, 0);   /* v runs bottom up here, so fx_tex's rows run top down like gl_tex's */
    p_BindFramebuffer(GL_FRAMEBUFFER, 0);
    glBindTexture(GL_TEXTURE_2D, fx_tex);
    return 1;
}
static void gl_setup(void) {
    glGenTextures(1, &gl_tex); glBindTexture(GL_TEXTURE_2D, gl_tex);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, 0x812F); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, 0x812F);   /* clamp to edge */
    glDisable(GL_DEPTH_TEST); glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
}
/* --shot-window: the next frame drawn is also copied out, from the back buffer before it is shown
   (reading the front buffer afterwards is not reliable on every system) */
static u32 *grab; static int grab_w, grab_h, grab_ok;
static void grab_and_swap(int cw, int ch, int want) {
    grab_ok = 0;
    if (want) {
        free(grab); grab = malloc((size_t)cw * ch * 4); grab_w = cw; grab_h = ch;
        if (grab) {
            for (int k = 0; k < 16 && glGetError() != GL_NO_ERROR; k++) {}   /* earlier errors are not this read's */
            glReadBuffer(GL_BACK); glPixelStorei(GL_PACK_ALIGNMENT, 4);
            glReadPixels(0, 0, cw, ch, 0x80E1, GL_UNSIGNED_BYTE, grab);
            grab_ok = glGetError() == GL_NO_ERROR;   /* a failed read leaves the buffer as it was: no picture then */
            for (int y = 0; y < ch / 2; y++) for (int x = 0; x < cw; x++) { u32 t = grab[y * cw + x]; grab[y * cw + x] = grab[(ch - 1 - y) * cw + x]; grab[(ch - 1 - y) * cw + x] = t; }
        }
    }
    plat_swap();
}
static void gl_present(const GfxFrame *f) {
    int cw = f->cw, ch = f->ch, w = f->w, h = f->h, fb_w = f->fb_w, fb_h = f->fb_h;
    glViewport(0, 0, cw, ch);
    glClearColor(0, 0, 0, 1); glClear(GL_COLOR_BUFFER_BIT);
    if (f->on_gpu) {   /* the picture is already on the graphics card: copy the visible part into the texture */
        glg_present(f->box[0], f->box[1], f->box[2], f->box[3]);
        gl_tw = fb_w; gl_th = fb_h;
    } else if (fb_w != gl_tw || fb_h != gl_th) {
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGB, fb_w, fb_h, 0, 0x80E1 /* BGRA */, GL_UNSIGNED_BYTE, f->fb);
        gl_tw = fb_w; gl_th = fb_h;
    } else glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, fb_w, fb_h, 0x80E1, GL_UNSIGNED_BYTE, f->fb);
    src_tex = gl_tex;
    if (f->fxaa && fxaa_pass(fb_w, fb_h)) { src_tex = fx_tex; glViewport(0, 0, cw, ch); }   /* fx_tex is bound now */
    if (f->upscale && fsr_present(f)) { glBindTexture(GL_TEXTURE_2D, gl_tex); grab_and_swap(cw, ch, f->grab); return; }
    int flt = f->filter ? GL_LINEAR : GL_NEAREST;
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, flt); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, flt);
    /* the picture's place in whole pixels, (cw - w) / 2 from the left and (ch - h) / 2 from the bottom, as FSR and Vulkan
       place it: a quad of +-w/cw in the full window put its edges half a pixel off when the bars were an odd size */
    glViewport((cw - w) / 2, (ch - h) / 2, w, h);
    if (f->filter != 2 || !sbl_use(fb_w, fb_h, w, h)) gls_use(gls_plain_program());
    gls_quad(-1, 1, 1, -1, 0, 0, 1, 1);
    glBindTexture(GL_TEXTURE_2D, gl_tex);   /* the next frame's picture is copied into gl_tex */
    grab_and_swap(cw, ch, f->grab);
}

static int gl_max_tex;   /* GL_MAX_TEXTURE_SIZE, read at init */
static int gfx_gl_max_picture(void) { return gl_max_tex; }
static int gfx_gl_init(int w, int h, const char *title) {
    const char *tst = getenv("DMRECOMP_GFX_TEST");   /* a test hook (a list): "nogl" behaves like a machine without OpenGL 3.3 */
    if (tst && strstr(tst, "nogl")) { fprintf(stderr, "[video] no OpenGL 3.3 core context (DMRECOMP_GFX_TEST)\n"); return 0; }
    if (!plat_surface_open(PLAT_SURF_GL, w, h, title)) return 0;   /* no OpenGL context: nothing is left open */
    if (!gls_init() || !gls_plain_program()) {   /* a context older than OpenGL 3.3, or one that cannot run the shaders */
        fprintf(stderr, "[video] this OpenGL context cannot run the picture shaders (OpenGL 3.3 is needed)\n");
        plat_surface_close();
        return 0;
    }
    gl_setup();
    { GLint m = 0; glGetIntegerv(0x0D33 /* GL_MAX_TEXTURE_SIZE */, &m); gl_max_tex = m > 0 ? (int)m : 0; }
    plat_surface_show();
    return 1;
}
static void gfx_gl_present(const GfxFrame *f) { plat_gl_vsync(f->vsync); gl_present(f); }
static const u32 *gfx_gl_grab(int *w, int *h) { if (!grab_ok) return NULL; grab_ok = 0; *w = grab_w; *h = grab_h; return grab; }   /* one-shot */

const GfxBackend gfx_gl_backend = {
    .name = "OpenGL", .hw = 1,
    .init = gfx_gl_init, .present = gfx_gl_present, .grab = gfx_gl_grab, .max_picture = gfx_gl_max_picture,
    .r_init = glg_init, .r_submit = glg_submit, .r_mask = glg_mask,
    .r_dirty = glg_dirty, .r_flush = glg_flush, .r_read = glg_read
};
