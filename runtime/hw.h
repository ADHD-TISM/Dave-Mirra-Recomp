/* Internal interfaces between runtime subsystems. */
#pragma once
#include "psx.h"
#include "pic_scale.h"
#include <stdio.h>
#ifndef _WIN32
#include <strings.h>
#define _stricmp strcasecmp   /* the runtime uses the Windows names */
#define _strnicmp strncasecmp
#endif

#define CLOCK_HZ 33868800u
#define CYCLES_PER_FRAME (CLOCK_HZ / 60u)     /* NTSC */
#define SCANLINES 263u
#define CYCLES_PER_LINE (CYCLES_PER_FRAME / SCANLINES)

enum { IRQ_VBLANK = 0, IRQ_GPU, IRQ_CDROM, IRQ_DMA, IRQ_TMR0, IRQ_TMR1, IRQ_TMR2,
       IRQ_SIO0, IRQ_SIO, IRQ_SPU, IRQ_PIO };

extern u32 i_stat, i_mask;
void irq_raise(int n);
void sched_kick(void);              /* force psx_sched on next CYC */

/* scheduled events */
enum { EV_VBLANK, EV_CD, EV_TMR0, EV_TMR1, EV_TMR2, EV_SIO, EV_COUNT };
void event_at(int ev, u64 when);
void event_cancel(int ev);

/* modules */
void gpu_init(void);
void gpu_write_gp0(u32 v);
void gpu_write_gp1(u32 v);
u32 gpu_read(void);
u32 gpu_stat(void);
void gpu_vblank(void);
extern u16 vram[512 * 1024];
typedef struct { int x, y, w, h, depth24, enabled; } DisplayArea;
void gpu_display_area(DisplayArea *d);
extern int g_gpu_scale;            /* requested internal resolution: 1, 2, 4 or 8, or 0 = match the window */
extern int g_gpu_match;            /* with g_gpu_scale 0: the scale the window asks for, 1 to 8 */
extern PicScale g_gpu_fit;         /* with g_gpu_scale 0 and gpu_gl: the exact scale the window asks for (pic_scale.h), xn 0 = none */
extern int g_gpu_fit_failed;       /* that one could not be made (gpu_set_scale sets it) */
int gpu_fitted(void);              /* 1 when the picture is drawn at such a scale now */
int gpu_scale_now(void);           /* the internal resolution in use: 1, 2, 4 or 8 (0 before gpu_init); drawn to fit: its whole part down */
extern int g_gpu_gl;               /* 1 = let the graphics card draw the 2x / 4x picture (gpu_gl setting; early prototype) */
int gpu_gl_scale(PicScale *p);     /* the scale (and exactly, in p) when the graphics card holds the picture (all queued drawing is done), else 0 */
void gpu_set_scale(void);           /* apply g_gpu_scale (safe at any time) */
const u16 *gpu_hires(int *scale);   /* high-resolution copy of VRAM, NULL at scale 1 */

void cd_init(const char *bin_path);
u8 cd_read_reg(u32 r);
void cd_write_reg(u32 r, u8 v);
void cd_event(void);
u32 cd_dma_read(u8 *dst, u32 bytes);
int cd_read_sector_raw(u32 lba, u8 *out2352);

void spu_init(void);
u16 spu_read(u32 a);
void spu_write(u32 a, u16 v);
void spu_dma_write(const u8 *src, u32 bytes);
void spu_dma_read(u8 *dst, u32 bytes);
void spu_render(s16 *out, int frames);   /* stereo, 44100 Hz */
void spu_cd_audio(const s16 *lr, int frames);

void mdec_write(u32 a, u32 v);
u32 mdec_read(u32 a);
void mdec_dma_in(u32 madr, u32 words);
void mdec_dma_out(u32 madr, u32 words);

void timers_init(void);
u32 timer_read(u32 a);
void timer_write(u32 a, u32 v);
void timer_event(int n);

void dma_write(u32 a, u32 v);
u32 dma_read(u32 a);

void sio_write(u32 a, u32 v, int size);
u32 sio_read(u32 a, int size);
void sio_event(void);

/* HLE BIOS */
void bios_init(void);
void bios_call_a(void);
void bios_call_b(void);
void bios_call_c(void);
void bios_syscall(void);
void bios_vblank(void);
void bios_report_stall(const char *tag, int all);   /* watchdog and host_quit: recent BIOS calls and pending card events */
int  bios_take_interrupt(void);     /* returns 1 if handled */
extern int bios_in_exception;

/* host */
void host_init(void);
void host_frame(void);              /* present + pump + pace */
u16  host_pad_buttons(int port);    /* active-low PS1 button word */
int host_pad_connected(int port);
void host_pad_read(int port, u16 *buttons, u8 axes[4]);   /* axes: right X, right Y, left X, left Y; 0x80 = centre */
void host_pad_rumble(int port, int small_on, int large);
void host_fatal(const char *fmt, ...);
void host_audio_push(const s16 *lr, int frames);
int  gte_sxy_seen(u32 xy);          /* widescreen: this screen position came out of the GTE since the last 3D drawing list */
void gte_sxy_clear(void);
extern int g_vertex_precision;      /* setting: corners keep the GTE's fraction of a pixel in the 2x to 8x picture */
extern int g_gte_prec_live;         /* gpu.c: that is happening now (the setting on, a scale above 1, CPU or GPU renderer) */
int  gte_prec_find(u32 xy, int *fx, int *fy);   /* -> 1 and eighths of a pixel; 0 never projected; -1 projected, fraction unusable */
void gte_prec_tidy(void);           /* after a list that was not the 3D scene: empties the table if it has filled up */
void gte_prec_block(u32 xy);        /* mem.c: a corner word the HUD part also uses gets no fraction in the 3D part */
/* logpriv.c: the user's profile folder written as %USERPROFILE% / $HOME in the log and in Copy log */
void log_private_init(void);
size_t log_redact(const char *in, char *out, size_t cap);
const char *log_path(const char *p);

/* module dispatch */
psx_fn psx_lookup(u32 addr);
void exe_load_main(void);
extern const char *g_disc_dir;
extern int g_log_bios;
