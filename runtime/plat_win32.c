/* Win32 platform: window, OpenGL context, keys, XInput gamepads, waveOut sound, clock. */
#if defined(_WIN32) && !defined(DM_SDL)   /* the whole file: see plat_sdl.c */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <mmsystem.h>
#include <GL/gl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define VK_NO_PROTOTYPES          /* the loader is opened at run time: nothing links against Vulkan */
#define VK_USE_PLATFORM_WIN32_KHR
#include "vulkan/vulkan.h"
#include "host.h"
const char *log_path(const char *p);   /* logpriv.c: the user's folder as %USERPROFILE% in a log line */

static HWND wnd;
static HDC dc;
static LARGE_INTEGER qpf;

/* ------------------------------------------------------------ input --- */
typedef struct { WORD buttons; BYTE lt, rt; SHORT lx, ly, rx, ry; } XPad;
typedef struct { DWORD packet; XPad pad; } XState;
typedef struct { WORD left, right; } XVib;
typedef DWORD (WINAPI *XInputGetState_t)(DWORD, XState *);
typedef DWORD (WINAPI *XInputSetState_t)(DWORD, XVib *);
static XInputGetState_t xinput_get;
static XInputSetState_t xinput_set;

static const int vk_of[HK_COUNT - 256] = {
    [HK_UP - 256] = VK_UP, [HK_DOWN - 256] = VK_DOWN, [HK_LEFT - 256] = VK_LEFT, [HK_RIGHT - 256] = VK_RIGHT,
    [HK_ENTER - 256] = VK_RETURN, [HK_BACKSPACE - 256] = VK_BACK, [HK_TAB - 256] = VK_TAB, [HK_SPACE - 256] = VK_SPACE,
    [HK_LSHIFT - 256] = VK_LSHIFT, [HK_RSHIFT - 256] = VK_RSHIFT, [HK_LCTRL - 256] = VK_LCONTROL, [HK_RCTRL - 256] = VK_RCONTROL,
    [HK_LALT - 256] = VK_LMENU, [HK_RALT - 256] = VK_RMENU, [HK_COMMA - 256] = VK_OEM_COMMA, [HK_PERIOD - 256] = VK_OEM_PERIOD,
    [HK_SLASH - 256] = VK_OEM_2, [HK_SEMICOLON - 256] = VK_OEM_1,
    [HK_NUM0 - 256] = VK_NUMPAD0, [HK_NUM1 - 256] = VK_NUMPAD1, [HK_NUM2 - 256] = VK_NUMPAD2, [HK_NUM3 - 256] = VK_NUMPAD3,
    [HK_NUM4 - 256] = VK_NUMPAD4, [HK_NUM5 - 256] = VK_NUMPAD5, [HK_NUM6 - 256] = VK_NUMPAD6, [HK_NUM7 - 256] = VK_NUMPAD7,
    [HK_NUM8 - 256] = VK_NUMPAD8, [HK_NUM9 - 256] = VK_NUMPAD9,
    [HK_ESCAPE - 256] = VK_ESCAPE, [HK_INSERT - 256] = VK_INSERT, [HK_DELETE - 256] = VK_DELETE, [HK_HOME - 256] = VK_HOME,
    [HK_END - 256] = VK_END, [HK_PAGEUP - 256] = VK_PRIOR, [HK_PAGEDOWN - 256] = VK_NEXT, [HK_CAPSLOCK - 256] = VK_CAPITAL,
    [HK_MINUS - 256] = VK_OEM_MINUS, [HK_EQUALS - 256] = VK_OEM_PLUS, [HK_LBRACKET - 256] = VK_OEM_4, [HK_RBRACKET - 256] = VK_OEM_6,
    [HK_BACKSLASH - 256] = VK_OEM_5, [HK_QUOTE - 256] = VK_OEM_7, [HK_GRAVE - 256] = VK_OEM_3,
    [HK_NUMADD - 256] = VK_ADD, [HK_NUMSUB - 256] = VK_SUBTRACT, [HK_NUMMUL - 256] = VK_MULTIPLY, [HK_NUMDIV - 256] = VK_DIVIDE,
    [HK_NUMDOT - 256] = VK_DECIMAL, [HK_NUMENTER - 256] = VK_RETURN,   /* Win32 reports the keypad's Enter as the main one: "numenter" is either */
    [HK_F1 - 256] = VK_F1, [HK_F2 - 256] = VK_F2, [HK_F3 - 256] = VK_F3, [HK_F4 - 256] = VK_F4, [HK_F5 - 256] = VK_F5,
    [HK_F6 - 256] = VK_F6, [HK_F7 - 256] = VK_F7, [HK_F8 - 256] = VK_F8, [HK_F9 - 256] = VK_F9, [HK_F10 - 256] = VK_F10,
    [HK_F11 - 256] = VK_F11, [HK_F12 - 256] = VK_F12 };
/* A key that went down since the last plat_pump, even if it is already up again: a tap shorter than a frame is not lost */
static unsigned char tapped[256];
static void key_went_down(WPARAM w, LPARAM l) {
    UINT vk = (UINT)w;
    int ext = (int)((l >> 24) & 1);
    if (l & (1 << 30)) return;   /* auto-repeat: the key is held, which GetAsyncKeyState sees */
    if (vk == VK_SHIFT) vk = MapVirtualKeyA((UINT)((l >> 16) & 0xff), MAPVK_VSC_TO_VK_EX);   /* the host asks for left or right */
    else if (vk == VK_CONTROL) vk = ext ? VK_RCONTROL : VK_LCONTROL;
    else if (vk == VK_MENU) vk = ext ? VK_RMENU : VK_LMENU;
    if (vk < 256) tapped[vk] = 1;
}
int plat_key(int code) {
    int vk = code < 256 ? code : code < HK_COUNT ? vk_of[code - 256] : 0;   /* letters and digits are their own virtual-key codes */
    return vk && GetForegroundWindow() == wnd && ((g_tap_hold && tapped[vk]) || (GetAsyncKeyState(vk) & 0x8000) != 0);
}
/* SDL2 gamepads: PlayStation, Switch and other pads that XInput does not see. Used only when SDL2.dll is in the game's
   own folder (never from the working directory or the search path); without it, XInput pads only, as before.
   Only the few calls needed are declared here, so nothing links against SDL. Xbox pads are left to XInput, so the
   same pad never counts twice. Player n gets XInput pad n when that is connected; otherwise the next SDL pad
   (one Xbox pad and one DualSense: the Xbox pad is player 1, the DualSense player 2). */
typedef struct SDLPad SDLPad;
static struct {
    int (__cdecl *init)(unsigned);
    int (__cdecl *set_hint)(const char *, const char *);
    int (__cdecl *num)(void);
    int (__cdecl *is_pad)(int);
    int (__cdecl *type_of)(int);
    int (__cdecl *device_id)(int);
    SDLPad *(__cdecl *open)(int);
    void (__cdecl *close)(SDLPad *);
    int (__cdecl *attached)(SDLPad *);
    void *(__cdecl *joystick)(SDLPad *);
    int (__cdecl *instance_id)(void *);
    unsigned char (__cdecl *button)(SDLPad *, int);
    short (__cdecl *axis)(SDLPad *, int);
    void (__cdecl *update)(void);
    int (__cdecl *rumble)(SDLPad *, uint16_t, uint16_t, unsigned);
    const char *(__cdecl *name)(SDLPad *);
    void (__cdecl *flush_events)(unsigned, unsigned);
} sdl;
static int sdl_on;
static SDLPad *sdl_pads[2];      /* SDL pads in the order they were found; a pad that is unplugged leaves its place */
static int sdl_player[2] = { -1, -1 };   /* which sdl_pads entry each player is reading, for rumble */
static int xi_connected[2];      /* XInput pad n answered at its last read */
static void sdl_load(void) {
    char path[MAX_PATH]; DWORD n = GetModuleFileNameA(NULL, path, sizeof path);
    if (!n || n >= sizeof path) return;
    char *slash = strrchr(path, '\\'); if (!slash || slash - path + 10 >= (long)sizeof path) return;
    strcpy(slash + 1, "SDL2.dll");
    HMODULE m = LoadLibraryExA(path, NULL, LOAD_WITH_ALTERED_SEARCH_PATH);   /* its own dependencies come from its folder */
    if (!m) return;
    void **f = (void **)&sdl;
    static const char *names[] = { "SDL_InitSubSystem", "SDL_SetHint", "SDL_NumJoysticks", "SDL_IsGameController",
        "SDL_GameControllerTypeForIndex", "SDL_JoystickGetDeviceInstanceID", "SDL_GameControllerOpen", "SDL_GameControllerClose",
        "SDL_GameControllerGetAttached", "SDL_GameControllerGetJoystick", "SDL_JoystickInstanceID", "SDL_GameControllerGetButton",
        "SDL_GameControllerGetAxis", "SDL_GameControllerUpdate", "SDL_GameControllerRumble", "SDL_GameControllerName", "SDL_FlushEvents" };
    for (size_t i = 0; i < sizeof names / sizeof *names; i++)
        if (!(f[i] = (void *)GetProcAddress(m, names[i]))) {   /* older than SDL 2.0.12 */
            fprintf(stderr, "[pad] %s has no %s (SDL 2.0.12 or later is needed); PlayStation and other pads are not used\n", log_path(path), names[i]);
            FreeLibrary(m); return;
        }
    sdl.set_hint("SDL_JOYSTICK_ALLOW_BACKGROUND_EVENTS", "1");   /* read without the focus too, as XInput is */
    sdl.set_hint("SDL_XINPUT_ENABLED", "0");                     /* XInput pads are read directly */
    sdl.set_hint("SDL_JOYSTICK_HIDAPI_XBOX", "0");
    sdl.set_hint("SDL_GAMECONTROLLER_USE_BUTTON_LABELS", "0");   /* by position (sdl_read): a Switch pad's B is Cross */
    if (sdl.init(0x2000 /* SDL_INIT_GAMECONTROLLER */) != 0) { fprintf(stderr, "[pad] SDL2 could not start its gamepad support\n"); return; }
    sdl_on = 1;
    fprintf(stderr, "[pad] SDL2 loaded from %s: PlayStation, Switch and other gamepads can be used\n", log_path(path));
}
static void sdl_scan(void) {   /* open pads that came in, drop pads that went */
    sdl.update();
    sdl.flush_events(0, 0xFFFF);   /* the pads are read directly: their events are dropped, not left to fill SDL's queue */
    for (int i = 0; i < 2; i++)
        if (sdl_pads[i] && !sdl.attached(sdl_pads[i])) { sdl.close(sdl_pads[i]); sdl_pads[i] = NULL; }
    int count = sdl.num();
    for (int d = 0; d < count; d++) {
        int type = sdl.type_of(d);
        if (!sdl.is_pad(d) || type == 1 || type == 2) continue;   /* SDL_CONTROLLER_TYPE_XBOX360, _XBOXONE: XInput has them */
        int id = sdl.device_id(d), have = 0, slot = -1;
        for (int i = 0; i < 2; i++) {
            if (sdl_pads[i] && sdl.instance_id(sdl.joystick(sdl_pads[i])) == id) have = 1;
            if (!sdl_pads[i] && slot < 0) slot = i;
        }
        if (have || slot < 0) continue;
        if ((sdl_pads[slot] = sdl.open(d)) != NULL) fprintf(stderr, "[pad] found %s (SDL)\n", sdl.name(sdl_pads[slot]) ? sdl.name(sdl_pads[slot]) : "a gamepad");
    }
}
static int sdl_read(int k, HostPad *p) {
    static const struct { int b; uint16_t bit; } map[] = {   /* SDL_GameControllerButton: by position, so Cross is A */
        { 11, HP_UP }, { 12, HP_DOWN }, { 13, HP_LEFT }, { 14, HP_RIGHT }, { 6, HP_START }, { 4, HP_BACK }, { 7, HP_LS }, { 8, HP_RS },
        { 9, HP_LB }, { 10, HP_RB }, { 0, HP_A }, { 1, HP_B }, { 2, HP_X }, { 3, HP_Y } };
    SDLPad *c = sdl_pads[k];
    if (!c) return 0;
    p->buttons = 0;
    for (size_t i = 0; i < sizeof map / sizeof *map; i++) if (sdl.button(c, map[i].b)) p->buttons |= map[i].bit;
    p->lt = (uint8_t)(sdl.axis(c, 4) >> 7); p->rt = (uint8_t)(sdl.axis(c, 5) >> 7);
    int ly = -sdl.axis(c, 1), ry = -sdl.axis(c, 3);   /* SDL sticks: +y is down */
    p->lx = sdl.axis(c, 0); p->ly = (int16_t)(ly > 32767 ? 32767 : ly);
    p->rx = sdl.axis(c, 2); p->ry = (int16_t)(ry > 32767 ? 32767 : ry);
    return 1;
}
int plat_pad_source(int n) {   /* XInput: its slot (no id to tell two pads apart there); SDL: the connection's own id, never reused */
    if (n < 0 || n > 1) return -1;
    if (xi_connected[n]) return 100 + n;
    int k = sdl_player[n];
    return k >= 0 && sdl_pads[k] ? 1000 + sdl.instance_id(sdl.joystick(sdl_pads[k])) : -1;
}
int plat_pad(int n, HostPad *p) {
    XState s;
    if (n < 0 || n > 1) return 0;
    /* a player on an SDL pad asks XInput only once a second: an empty XInput slot is slow to ask (host_common.c) */
    static unsigned xi_wait[2]; static int on_sdl[2];
    int asked = !(on_sdl[n] && xi_wait[n]++ % 60);
    xi_connected[n] = asked && xinput_get && xinput_get((DWORD)n, &s) == 0;
    on_sdl[n] = 0;
xinput:
    if (xi_connected[n]) {
        sdl_player[n] = -1;
        p->buttons = s.pad.buttons; p->lt = s.pad.lt; p->rt = s.pad.rt;
        p->lx = s.pad.lx; p->ly = s.pad.ly; p->rx = s.pad.rx; p->ry = s.pad.ry;
        return 1;
    }
    sdl_player[n] = -1;
    if (sdl_on) {
        sdl_scan();
        /* players without an XInput pad take the SDL pads in the order found: player 2 skips the one player 1 has */
        int skip = n == 1 && !xi_connected[0] ? 1 : 0;
        for (int k = 0; k < 2; k++) {
            if (!sdl_pads[k]) continue;
            if (skip) { skip--; continue; }
            if (sdl_read(k, p)) { sdl_player[n] = k; on_sdl[n] = 1; return 1; }
        }
    }
    /* the SDL pad went while XInput was not asked this turn: ask it now, so a pad that came there is not missed */
    if (!asked) { asked = 1; xi_connected[n] = xinput_get && xinput_get((DWORD)n, &s) == 0; goto xinput; }
    return 0;
}
void plat_pad_rumble(int n, uint16_t large, uint16_t small) {
    if (n < 0 || n > 1) return;
    if (sdl_on && sdl_player[n] >= 0 && sdl_pads[sdl_player[n]]) { sdl.rumble(sdl_pads[sdl_player[n]], large, small, 60000); return; }
    XVib vib = { large, small };   /* large motor left, small motor right */
    if (xinput_set) xinput_set((DWORD)n, &vib);
}

/* ------------------------------------------------------------ audio --- */
/* The game produces 735 sound frames per video frame, and video frames are paced at 59.94 Hz, so sound arrives at
   44056 frames a second against the device's 44100: left alone the queue drains and sits near empty, and every slow
   frame (a scene change, a movie starting) left it empty for a moment, which crackled. As in plat_sdl.c: the device
   starts once a cushion of AQ_TARGET frames is queued, the queue is steered toward it by stretching or squeezing each
   block a few frames, and running dry pauses the device for one clean gap while the cushion is rebuilt. */
#define NBUF 16
#define BUF_FRAMES 512
#define AQ_TARGET 3072   /* frames the queue is steered toward; the device starts once it is reached */
#define AQ_GAIN 128      /* frames of queue error per frame of correction */
#define AQ_STEP 12       /* the most a block is stretched or squeezed (1.6%) */
#define AQ_MAX 7168      /* above this the block is dropped: the device is far behind */
static HWAVEOUT wo;
static WAVEHDR hdr[NBUF];
static int16_t abuf[NBUF][BUF_FRAMES * 2];
static int afill, acur, audio_started;

void plat_audio_init(void) {
    WAVEFORMATEX f = { WAVE_FORMAT_PCM, 2, 44100, 44100 * 4, 4, 16, 0 };
    if (waveOutOpen(&wo, WAVE_MAPPER, &f, 0, 0, CALLBACK_NULL) != MMSYSERR_NOERROR) { wo = NULL; return; }
    waveOutPause(wo);   /* until the cushion is there (plat_audio_push starts it) */
    for (int i = 0; i < NBUF; i++) {
        hdr[i].lpData = (LPSTR)abuf[i]; hdr[i].dwBufferLength = BUF_FRAMES * 4;
        hdr[i].dwFlags = WHDR_DONE;
    }
}
static void audio_queue(const int16_t *lr, int frames) {
    for (int i = 0; i < frames; i++) {
        WAVEHDR *h = &hdr[acur];
        if (afill == 0) {
            if (!(h->dwFlags & WHDR_DONE)) return;   /* queue full: drop */
            if (h->dwFlags & WHDR_PREPARED) waveOutUnprepareHeader(wo, h, sizeof *h);
        }
        abuf[acur][afill * 2] = lr[i * 2]; abuf[acur][afill * 2 + 1] = lr[i * 2 + 1];
        if (++afill == BUF_FRAMES) {
            h->dwBufferLength = BUF_FRAMES * 4; h->dwFlags = 0;
            waveOutPrepareHeader(wo, h, sizeof *h);
            waveOutWrite(wo, h, sizeof *h);
            afill = 0; acur = (acur + 1) % NBUF;
        }
    }
}
void plat_audio_push(const int16_t *lr, int frames) {
    static int16_t out[(4096 + AQ_STEP) * 2];
    static unsigned underruns, pushes;
    if (!wo || frames <= 0 || frames > 4096) return;
    pushes++;
    int pending = 0;   /* blocks handed to the device and not played yet */
    for (int i = 0; i < NBUF; i++) if (!(hdr[i].dwFlags & WHDR_DONE)) pending++;
    int q = pending * BUF_FRAMES + afill;
    if (audio_started && pending == 0) {   /* ran dry: one clean gap while the cushion is rebuilt, not a train of clicks */
        if (pushes > 120 && underruns++ < 20) fprintf(stderr, "[audio] underrun %u at block %u\n", underruns, pushes);
        audio_started = 0;
        waveOutPause(wo);
    }
    if (q > AQ_MAX) return;   /* the device is far behind: drop */
    int d = audio_started ? (AQ_TARGET - q) / AQ_GAIN : 0;   /* no steering while the cushion is being built */
    d = d > AQ_STEP ? AQ_STEP : d < -AQ_STEP ? -AQ_STEP : d;
    int m = frames + d;
    if (frames < 2 + AQ_STEP || m == frames) audio_queue(lr, m = frames);
    else {   /* resample frames -> m by linear interpolation, end to end */
        for (int i = 0; i < m; i++) {
            int64_t pos = (int64_t)i * (frames - 1) * 256 / (m - 1);
            int a = (int)(pos >> 8), f = (int)(pos & 255), b = a + 1 < frames ? a + 1 : a;
            for (int c = 0; c < 2; c++) out[i * 2 + c] = (int16_t)((lr[a * 2 + c] * (256 - f) + lr[b * 2 + c] * f) >> 8);
        }
        audio_queue(out, m);
    }
    if (!audio_started && q + m >= AQ_TARGET) { audio_started = 1; waveOutRestart(wo); }
}

/* ------------------------------------------------------------ video --- */
/* the pointer is hidden in fullscreen, except while the in-game menu is open. ShowCursor keeps a count: it is
   stepped only when the state changes, until the count gives the state wanted. */
static int fs_on, menu_cursor, cursor_hidden;
static void cursor_update(void) {
    int hide = fs_on && !menu_cursor;
    if (hide == cursor_hidden) return;
    if (hide) { while (ShowCursor(FALSE) >= 0) {} }
    else while (ShowCursor(TRUE) < 0) {}
    cursor_hidden = hide;
}
void plat_menu_cursor(int on) { menu_cursor = on; cursor_update(); }
void plat_set_fullscreen(int on, int fs_w, int fs_h) {
    static WINDOWPLACEMENT saved = { sizeof saved };
    static int is_on;
    static char mode_dev[CCHDEVICENAME]; static int mode_changed;
    if (on == is_on) return;
    if (on) {
        MONITORINFOEXA mi = { { sizeof mi } };
        GetWindowPlacement(wnd, &saved);
        GetMonitorInfoA(MonitorFromWindow(wnd, MONITOR_DEFAULTTONEAREST), (MONITORINFO *)&mi);
        if (fs_w > 0) {   /* a fullscreen resolution other than the desktop's: switch the display mode */
            DEVMODEA dm = { 0 };
            dm.dmSize = sizeof dm; dm.dmPelsWidth = fs_w; dm.dmPelsHeight = fs_h; dm.dmFields = DM_PELSWIDTH | DM_PELSHEIGHT;
            if (ChangeDisplaySettingsExA(mi.szDevice, &dm, NULL, CDS_FULLSCREEN, NULL) == DISP_CHANGE_SUCCESSFUL) {
                snprintf(mode_dev, sizeof mode_dev, "%s", mi.szDevice); mode_changed = 1;
                GetMonitorInfoA(MonitorFromWindow(wnd, MONITOR_DEFAULTTONEAREST), (MONITORINFO *)&mi);
            } else fprintf(stderr, "[video] the display cannot switch to %dx%d; using the desktop resolution\n", fs_w, fs_h);
        }
        SetWindowLongA(wnd, GWL_STYLE, WS_POPUP | WS_VISIBLE);
        SetWindowPos(wnd, HWND_TOP, mi.rcMonitor.left, mi.rcMonitor.top, mi.rcMonitor.right - mi.rcMonitor.left,
                     mi.rcMonitor.bottom - mi.rcMonitor.top, SWP_FRAMECHANGED);
    } else {
        if (mode_changed) { ChangeDisplaySettingsExA(mode_dev, NULL, NULL, 0, NULL); mode_changed = 0; }
        SetWindowLongA(wnd, GWL_STYLE, WS_OVERLAPPEDWINDOW | WS_VISIBLE);
        SetWindowPlacement(wnd, &saved);
        SetWindowPos(wnd, NULL, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_FRAMECHANGED);
    }
    is_on = on;
    fs_on = on; cursor_update();
}
void plat_set_title(const char *title) { SetWindowTextA(wnd, title); }
#include <io.h>
int plat_stderr_same(FILE *f) {   /* the same file: same volume and file index, of the file already opened */
    BY_HANDLE_FILE_INFORMATION a, b;
    HANDLE e = GetStdHandle(STD_ERROR_HANDLE), h = (HANDLE)_get_osfhandle(_fileno(f));
    if (!e || e == INVALID_HANDLE_VALUE || h == INVALID_HANDLE_VALUE || _fileno(f) == 2) return 0;   /* 2: stderr was closed */
    return GetFileInformationByHandle(e, &a) && GetFileInformationByHandle(h, &b) && a.dwVolumeSerialNumber == b.dwVolumeSerialNumber
           && a.nFileIndexHigh == b.nFileIndexHigh && a.nFileIndexLow == b.nFileIndexLow;
}
int plat_clipboard_set(const char *utf8) {   /* as Unicode text, so a path with other letters comes out right */
    int wn = MultiByteToWideChar(CP_UTF8, 0, utf8, -1, NULL, 0);
    if (wn <= 0) return 0;
    HGLOBAL g = GlobalAlloc(GMEM_MOVEABLE, (size_t)wn * sizeof(wchar_t));
    if (!g) return 0;
    wchar_t *w = GlobalLock(g);
    if (!w) { GlobalFree(g); return 0; }
    MultiByteToWideChar(CP_UTF8, 0, utf8, -1, w, wn);
    GlobalUnlock(g);
    int open = 0;   /* clipboard history and other programs hold the clipboard for a moment after each change */
    for (int k = 0; k < 5 && !(open = OpenClipboard(wnd)); k++) Sleep(10);
    if (!open) { GlobalFree(g); return 0; }
    int ok = EmptyClipboard() && SetClipboardData(CF_UNICODETEXT, g) != NULL;
    CloseClipboard();
    if (!ok) GlobalFree(g);   /* the clipboard owns it only once SetClipboardData took it */
    return ok;
}
int plat_wants_fullscreen(void) { return 0; }

/* DMRECOMP_WATCH_PID=<pid>: the launcher (one-folder build), which RecompLauncher's Close Game ends. When that process
   ends, close the window as its close button does, and end the game if it is still running WATCH_WAIT_MS later; before
   the window exists there is nothing to keep, so the game just ends. Set up at the very start (plat_watch_program),
   read once; without the variable nothing changes. */
#define WATCH_WAIT_MS 10000
/* The watch never waits on its own log line: the line goes out from a thread of its own, straight to the stderr handle
   (not through stdio, whose lock a hung game may hold), so a full pipe or a held lock cannot stop the close or the end.
   The end after WATCH_WAIT_MS is not logged: it comes without the game's [exit] report, which says as much. */
static DWORD WINAPI watch_say_thread(LPVOID s) {
    HANDLE e = GetStdHandle(STD_ERROR_HANDLE);
    DWORD n;
    if (e && e != INVALID_HANDLE_VALUE) WriteFile(e, s, (DWORD)strlen((const char *)s), &n, NULL);
    return 0;
}
static void watch_say(const char *s) {
    HANDLE t = CreateThread(NULL, 0, watch_say_thread, (LPVOID)s, 0, NULL);
    if (t) CloseHandle(t);
}
static DWORD WINAPI watch_program(LPVOID p) {
    WaitForSingleObject((HANDLE)p, INFINITE);
    HWND w = *(HWND volatile *)&wnd;   /* one read: the window the main thread made, or none yet */
    if (!w) TerminateProcess(GetCurrentProcess(), 1);   /* no window yet: nothing to keep, the game just ends */
    PostMessageA(w, WM_CLOSE, 0, 0);
    watch_say("[launcher gone] the program that started the game has ended: closing the game\n");
    Sleep(WATCH_WAIT_MS);
    TerminateProcess(GetCurrentProcess(), 1);   /* it did not close within WATCH_WAIT_MS */
    return 0;
}
static ULONGLONG created(HANDLE h) {
    FILETIME c, x, k, u;
    return GetProcessTimes(h, &c, &x, &k, &u) ? ((ULONGLONG)c.dwHighDateTime << 32) | c.dwLowDateTime : 0;
}
void plat_watch_program(void) {
    const char *e = getenv("DMRECOMP_WATCH_PID");
    DWORD pid = e ? (DWORD)strtoul(e, NULL, 10) : 0;
    if (!pid) return;
    HANDLE h = OpenProcess(SYNCHRONIZE | PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    DWORD err = h ? 0 : GetLastError();
    /* gone already (error 87), or the id now names another process: newer than the game, or one it may not open (error 5;
       the launcher runs as the same user, so it can always be opened): the launcher ended before the game started */
    ULONGLONG them = h ? created(h) : 0, us = created(GetCurrentProcess());
    if (err == ERROR_INVALID_PARAMETER || err == ERROR_ACCESS_DENIED || (them && us && them > us)) {
        fprintf(stderr, "[launcher gone] the program that started the game has already ended: the game ends\n");
        ExitProcess(1);
    }
    if (!h) { fprintf(stderr, "[launcher gone] cannot open process %lu (error %lu): not watched\n", (unsigned long)pid, (unsigned long)err); return; }
    HANDLE t = CreateThread(NULL, 0, watch_program, h, 0, NULL);
    if (t) CloseHandle(t); else CloseHandle(h);
}

static int mouse_buttons, mouse_wheel_acc;
static int mouse_pressed;   /* buttons that went down since the last plat_pump (the menu reads clicks from these) */
static LRESULT CALLBACK wndproc(HWND h, UINT m, WPARAM w, LPARAM l) {
    switch (m) {
    case WM_KEYDOWN: key_went_down(w, l); break;
    case WM_SYSKEYDOWN:
        if (w == VK_RETURN && !(l & (1 << 30))) { host_hotkey(HOT_FULLSCREEN); return 0; }
        key_went_down(w, l);
        break;
    /* the mouse: the host reads these through plat_mouse */
    case WM_LBUTTONDOWN: case WM_RBUTTONDOWN: case WM_MBUTTONDOWN: case WM_XBUTTONDOWN: {
        int bit = m == WM_LBUTTONDOWN ? 1 : m == WM_RBUTTONDOWN ? 2 : m == WM_MBUTTONDOWN ? 4 : (HIWORD(w) == XBUTTON1 ? 8 : 16);
        if (!mouse_buttons) SetCapture(h);   /* the release arrives even when the pointer has left the window */
        mouse_buttons |= bit; mouse_pressed |= bit;
        return m == WM_XBUTTONDOWN ? TRUE : 0;
    }
    case WM_LBUTTONUP: case WM_RBUTTONUP: case WM_MBUTTONUP: case WM_XBUTTONUP: {
        int bit = m == WM_LBUTTONUP ? 1 : m == WM_RBUTTONUP ? 2 : m == WM_MBUTTONUP ? 4 : (HIWORD(w) == XBUTTON1 ? 8 : 16);
        mouse_buttons &= ~bit;
        if (!mouse_buttons) ReleaseCapture();
        return m == WM_XBUTTONUP ? TRUE : 0;
    }
    case WM_MOUSEWHEEL:
        mouse_wheel_acc += GET_WHEEL_DELTA_WPARAM(w);
        return 0;
    case WM_KILLFOCUS: mouse_buttons = mouse_pressed = 0; ReleaseCapture(); memset(tapped, 0, sizeof tapped); break;
    case WM_CAPTURECHANGED: mouse_buttons = 0; break;   /* the capture was taken away: the releases will not arrive */
    case WM_MOUSEACTIVATE:   /* the click that brings the window to the front is not a press in the game */
        if (GetForegroundWindow() != h && LOWORD(l) == HTCLIENT) return MA_ACTIVATEANDEAT;
        break;
    case WM_SYSCOMMAND:   /* F10 or Alt alone would put the window in menu mode, and the next arrow key would open the system menu and stop the game */
        if ((w & 0xfff0) == SC_KEYMENU && l == 0) return 0;
        break;
    case WM_CLOSE: host_quit(); return 0;
    case WM_PAINT: { PAINTSTRUCT ps; BeginPaint(h, &ps); EndPaint(h, &ps); return 0; }
    case WM_ERASEBKGND: return 1;
    }
    return DefWindowProcA(h, m, w, l);
}

void plat_init(void) {
    timeBeginPeriod(1);
    QueryPerformanceFrequency(&qpf);
    HMODULE xi = LoadLibraryA("xinput1_4.dll");
    if (!xi) xi = LoadLibraryA("xinput9_1_0.dll");
    if (xi) xinput_get = (XInputGetState_t)(void *)GetProcAddress(xi, "XInputGetState");
    if (xi) xinput_set = (XInputSetState_t)(void *)GetProcAddress(xi, "XInputSetState");
    sdl_load();
}
static HGLRC glrc;
void plat_surface_close(void) {
    if (glrc) { wglMakeCurrent(NULL, NULL); wglDeleteContext(glrc); glrc = NULL; }
    if (wnd) { if (dc) ReleaseDC(wnd, dc); DestroyWindow(wnd); }
    wnd = NULL; dc = NULL;
}
typedef BOOL (WINAPI *gl_swap_fn)(int);
static gl_swap_fn gl_swap_interval;   /* wglSwapIntervalEXT of the current context, or NULL */
static int gl_vsync_now;              /* the swap interval it has */
void plat_gl_vsync(int on) {
    if (!glrc || on == gl_vsync_now) return;
    if (!gl_swap_interval || !gl_swap_interval(on ? 1 : 0)) fprintf(stderr, "[video] OpenGL: the swap interval could not be set\n");
    gl_vsync_now = on;   /* asked once either way */
}
/* Which monitor the window opens on (setting monitor, from Mat Hoffman 2 and BMX 2):
     auto (the default): where Windows puts a new window, as before;
     primary: the primary monitor;
     anything else: the monitor of that exact name (the monitor's own name, e.g. "Dell AW3418DW"), then "Name#k" the
     k-th of that name, then the first whose name contains it, ignoring case; the primary one when none is connected.
   Windows' device names (\\.\DISPLAYn) change between boots; the monitor's own name does not. Fullscreen then takes
   the monitor the window is on. */
typedef struct { char name[64], key[72]; RECT work; int primary; } Mon;
static Mon mons[16]; static int nmons;
int plat_monitor_count(void) { return nmons; }
const char *plat_monitor_key(int i) { return i >= 0 && i < nmons ? mons[i].key : ""; }
static void mon_friendly_name(const char *dev, char *out, size_t n) {   /* the monitor's own name for \\.\DISPLAYn */
    out[0] = 0;
    static DISPLAYCONFIG_PATH_INFO paths[128]; static DISPLAYCONFIG_MODE_INFO modes[256];   /* when a window opens, one thread */
    UINT32 np = 0, nm = 0; LONG rc = ERROR_INSUFFICIENT_BUFFER;
    for (int tries = 0; tries < 3 && rc == ERROR_INSUFFICIENT_BUFFER; tries++) {   /* a dock or a monitor changing meanwhile */
        if (GetDisplayConfigBufferSizes(QDC_ONLY_ACTIVE_PATHS, &np, &nm) != ERROR_SUCCESS || !np || np > 128 || nm > 256) return;
        rc = QueryDisplayConfig(QDC_ONLY_ACTIVE_PATHS, &np, paths, &nm, modes, NULL);
    }
    if (rc != ERROR_SUCCESS) return;
    for (UINT32 i = 0; i < np; i++) {
        DISPLAYCONFIG_SOURCE_DEVICE_NAME s; memset(&s, 0, sizeof s);
        s.header.type = DISPLAYCONFIG_DEVICE_INFO_GET_SOURCE_NAME; s.header.size = sizeof s;
        s.header.adapterId = paths[i].sourceInfo.adapterId; s.header.id = paths[i].sourceInfo.id;
        if (DisplayConfigGetDeviceInfo(&s.header) != ERROR_SUCCESS) continue;
        char sd[64] = ""; WideCharToMultiByte(CP_UTF8, 0, s.viewGdiDeviceName, -1, sd, sizeof sd, NULL, NULL);
        if (_stricmp(sd, dev)) continue;
        DISPLAYCONFIG_TARGET_DEVICE_NAME t; memset(&t, 0, sizeof t);
        t.header.type = DISPLAYCONFIG_DEVICE_INFO_GET_TARGET_NAME; t.header.size = sizeof t;
        t.header.adapterId = paths[i].targetInfo.adapterId; t.header.id = paths[i].targetInfo.id;
        if (DisplayConfigGetDeviceInfo(&t.header) == ERROR_SUCCESS && t.monitorFriendlyDeviceName[0]) {
            char full[256];
            if (WideCharToMultiByte(CP_UTF8, 0, t.monitorFriendlyDeviceName, -1, full, sizeof full, NULL, NULL) > 0) {
                size_t k = strlen(full);   /* cut to 56 bytes at a character boundary, so "Name#k" fits the setting's 63 */
                if (k > 56) { k = 56; while (k > 0 && ((unsigned char)full[k] & 0xc0) == 0x80) k--; full[k] = 0; }
                snprintf(out, n, "%s", full);
            }
        }
        return;
    }
}
static BOOL CALLBACK mon_cb(HMONITOR m, HDC d, LPRECT r, LPARAM p) {
    (void)d; (void)r; (void)p;
    MONITORINFOEXA mi; mi.cbSize = sizeof mi;
    if (nmons >= 16 || !GetMonitorInfoA(m, (MONITORINFO *)&mi)) return TRUE;
    Mon *o = &mons[nmons++];
    mon_friendly_name(mi.szDevice, o->name, sizeof o->name);
    if (!o->name[0]) snprintf(o->name, sizeof o->name, "%s", mi.szDevice);   /* no name from the monitor */
    o->work = mi.rcWork; o->primary = (mi.dwFlags & MONITORINFOF_PRIMARY) != 0;
    return TRUE;
}
static int mon_contains(const char *hay, const char *needle) {   /* case ignored */
    size_t n = strlen(needle);
    for (; *hay; hay++) if (!_strnicmp(hay, needle, n)) return 1;
    return 0;
}
static int mon_pick(void) {   /* -> the monitor to open on, or -1: where Windows puts it (auto) */
    nmons = 0;
    EnumDisplayMonitors(NULL, NULL, mon_cb, 0);
    int prim = -1;
    for (int i = 0; i < nmons; i++) {   /* the menu's key: "Name#k" for the k-th of a repeated name */
        int k = 1;
        for (int j = 0; j < i; j++) if (!_stricmp(mons[j].name, mons[i].name)) k++;
        if (k == 1) snprintf(mons[i].key, sizeof mons[i].key, "%s", mons[i].name);
        else snprintf(mons[i].key, sizeof mons[i].key, "%s#%d", mons[i].name, k);
        if (mons[i].primary && prim < 0) prim = i;
    }
    static int said;
    if (!said) { said = 1; for (int i = 0; i < nmons; i++) fprintf(stderr, "[video] monitor %d: %s%s\n", i + 1, mons[i].key, mons[i].primary ? " (primary)" : ""); }
    if (!g_monitor[0] || !_stricmp(g_monitor, "auto") || !nmons) return -1;
    if (!_stricmp(g_monitor, "primary")) return prim;
    for (int i = 0; i < nmons; i++) if (!_stricmp(mons[i].key, g_monitor)) return i;   /* the name, or Name#k */
    int hash = 0;
    { const char *h = strrchr(g_monitor, '#'); hash = h && h[1] >= '1' && h[1] <= '9'; }
    if (!hash) for (int i = 0; i < nmons; i++) if (mon_contains(mons[i].name, g_monitor)) return i;
    static int warned;
    if (!warned) { warned = 1; fprintf(stderr, "[video] monitor \"%s\" is not connected: the primary monitor is used\n", g_monitor); }
    return prim;
}
int plat_surface_open(int kind, int w, int h, const char *title) {
    plat_surface_close();   /* a pixel format can be set on a window only once, so each attempt gets a new window */
    WNDCLASSA wc = { 0 };
    wc.lpfnWndProc = wndproc; wc.hInstance = GetModuleHandleA(NULL);
    wc.lpszClassName = "dmrecomp"; wc.hCursor = LoadCursor(NULL, IDC_ARROW); wc.style = CS_OWNDC;
    RegisterClassA(&wc);   /* fails harmlessly when the class exists from an earlier attempt */
    RECT r = { 0, 0, w, h };
    AdjustWindowRect(&r, WS_OVERLAPPEDWINDOW, FALSE);
    /* hidden until plat_surface_show: a failed attempt, or a backend that cannot use the surface, never flashes a window or takes the keyboard focus */
    int mi = mon_pick(), x = CW_USEDEFAULT, y = CW_USEDEFAULT;
    int ww = r.right - r.left, wh = r.bottom - r.top;
    if (mi >= 0) {   /* centred in the monitor's work area, and no larger, so the window is on it (fullscreen takes the monitor
                        the window is on) */
        RECT a = mons[mi].work;
        if (ww > a.right - a.left) ww = a.right - a.left;
        if (wh > a.bottom - a.top) wh = a.bottom - a.top;
        x = a.left + ((a.right - a.left) - ww) / 2; y = a.top + ((a.bottom - a.top) - wh) / 2;
    }
    wnd = CreateWindowA("dmrecomp", title, WS_OVERLAPPEDWINDOW,
                        x, y, ww, wh, NULL, NULL, wc.hInstance, NULL);
    if (!wnd) { fprintf(stderr, "[video] cannot open a window\n"); return 0; }
    dc = GetDC(wnd);
    if (kind == PLAT_SURF_GL) {
        PIXELFORMATDESCRIPTOR pfd = { sizeof pfd, 1, PFD_DRAW_TO_WINDOW | PFD_SUPPORT_OPENGL | PFD_DOUBLEBUFFER, PFD_TYPE_RGBA, 32 };
        int pf = ChoosePixelFormat(dc, &pfd);
        if (!pf || !SetPixelFormat(dc, pf, &pfd)) { plat_surface_close(); return 0; }
        /* an OpenGL 3.3 core context: wglCreateContextAttribsARB is found through a plain context made current first, which is then dropped */
        glrc = wglCreateContext(dc);
        if (!glrc || !wglMakeCurrent(dc, glrc)) { plat_surface_close(); return 0; }
        typedef HGLRC (WINAPI *ctx_fn)(HDC, HGLRC, const int *);
        ctx_fn make_ctx = (ctx_fn)(void *)wglGetProcAddress("wglCreateContextAttribsARB");
        static const int attribs[] = { 0x2091 /* major */, 3, 0x2092 /* minor */, 3, 0x9126 /* profile */, 1 /* core */, 0 };
        HGLRC core = make_ctx ? make_ctx(dc, NULL, attribs) : NULL;
        if (!core) { fprintf(stderr, "[video] no OpenGL 3.3 core context\n"); plat_surface_close(); return 0; }
        wglMakeCurrent(NULL, NULL); wglDeleteContext(glrc); glrc = core;
        if (!wglMakeCurrent(dc, glrc)) { plat_surface_close(); return 0; }
        /* pacing is done by host_frame, so do not also wait for the monitor (vsync: plat_gl_vsync) */
        gl_swap_interval = (gl_swap_fn)(void *)wglGetProcAddress("wglSwapIntervalEXT");
        if (gl_swap_interval) gl_swap_interval(0);
        gl_vsync_now = 0;
    } else if (kind != PLAT_SURF_SOFT && kind != PLAT_SURF_VK) { plat_surface_close(); return 0; }   /* a kind this platform does not know */
    return 1;
}
void plat_surface_show(void) { if (wnd) ShowWindow(wnd, SW_SHOW); }
static PFN_vkGetInstanceProcAddr vk_gipa;
void *plat_vk_loader(void) {
    if (!vk_gipa) {
        HMODULE m = LoadLibraryA("vulkan-1.dll");
        if (m) vk_gipa = (PFN_vkGetInstanceProcAddr)(void *)GetProcAddress(m, "vkGetInstanceProcAddr");
    }
    return (void *)vk_gipa;
}
int plat_vk_extensions(const char **names, int max) {
    if (max < 2) return 0;
    names[0] = "VK_KHR_surface"; names[1] = "VK_KHR_win32_surface";
    return 2;
}
int plat_vk_surface(void *instance, uint64_t *surface) {
    PFN_vkCreateWin32SurfaceKHR create = vk_gipa && wnd ? (PFN_vkCreateWin32SurfaceKHR)(void *)vk_gipa((VkInstance)instance, "vkCreateWin32SurfaceKHR") : NULL;
    if (!create) return 0;
    VkWin32SurfaceCreateInfoKHR ci = { .sType = VK_STRUCTURE_TYPE_WIN32_SURFACE_CREATE_INFO_KHR, .hinstance = GetModuleHandleA(NULL), .hwnd = wnd };
    VkSurfaceKHR s = VK_NULL_HANDLE;
    if (create((VkInstance)instance, &ci, NULL, &s) != VK_SUCCESS) return 0;
    *surface = (uint64_t)s;
    return 1;
}
void plat_client_size(int *w, int *h) { RECT cr; GetClientRect(wnd, &cr); *w = cr.right; *h = cr.bottom; }
void plat_swap(void) { SwapBuffers(dc); }
void *plat_gl_proc(const char *name) { return (void *)wglGetProcAddress(name); }
/* without OpenGL, GDI stretches the picture */
int plat_soft_max_picture(void) { return 0; }   /* StretchDIBits takes a bitmap of any size */
void plat_soft_present(const uint32_t *fb, int fb_w, int fb_h, int cw, int ch, int w, int h, int smooth) {
    BITMAPINFO bi = { 0 };
    bi.bmiHeader.biSize = sizeof bi.bmiHeader; bi.bmiHeader.biWidth = fb_w; bi.bmiHeader.biHeight = -fb_h;
    bi.bmiHeader.biPlanes = 1; bi.bmiHeader.biBitCount = 32; bi.bmiHeader.biCompression = BI_RGB;
    PatBlt(dc, 0, 0, cw, (ch - h) / 2, BLACKNESS);
    PatBlt(dc, 0, (ch + h) / 2, cw, ch, BLACKNESS);
    PatBlt(dc, 0, 0, (cw - w) / 2, ch, BLACKNESS);
    PatBlt(dc, (cw + w) / 2, 0, cw, ch, BLACKNESS);
    SetStretchBltMode(dc, smooth ? HALFTONE : COLORONCOLOR);
    if (smooth) SetBrushOrgEx(dc, 0, 0, NULL);
    StretchDIBits(dc, (cw - w) / 2, (ch - h) / 2, w, h, 0, 0, fb_w, fb_h, fb, &bi, DIB_RGB_COLORS, SRCCOPY);
}
int plat_focused(void) { return GetForegroundWindow() == wnd; }
int plat_replace_file(const char *from, const char *to) { return MoveFileExA(from, to, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) != 0; }
void plat_mouse(int *buttons, int *wheel) {
    if (GetForegroundWindow() != wnd) { *buttons = *wheel = 0; mouse_wheel_acc = 0; return; }
    *buttons = mouse_buttons;
    *wheel = mouse_wheel_acc / WHEEL_DELTA; mouse_wheel_acc -= *wheel * WHEEL_DELTA;
}
int plat_mouse_pressed(void) { return GetForegroundWindow() == wnd ? mouse_pressed : 0; }
int plat_mouse_pos(int *x, int *y) {
    POINT pt; RECT cr;
    if (GetForegroundWindow() != wnd || !GetCursorPos(&pt) || !ScreenToClient(wnd, &pt) || !GetClientRect(wnd, &cr)) return 0;
    if (pt.x < 0 || pt.y < 0 || pt.x >= cr.right || pt.y >= cr.bottom) return 0;
    *x = pt.x; *y = pt.y;
    return 1;
}
void plat_pump(void) {
    MSG m;
    memset(tapped, 0, sizeof tapped);   /* a tap counts until the next pump: one frame */
    mouse_pressed = 0;
    while (PeekMessageA(&m, NULL, 0, 0, PM_REMOVE)) { TranslateMessage(&m); DispatchMessageA(&m); }
}

/* ------------------------------------------------------------- misc --- */
double plat_now_ms(void) { LARGE_INTEGER t; QueryPerformanceCounter(&t); return (double)t.QuadPart * 1000.0 / (double)qpf.QuadPart; }
void plat_sleep_ms(int ms) { Sleep((DWORD)ms); }
void plat_message(const char *text) { MessageBoxA(wnd, text, "dmrecomp", MB_ICONERROR); }
void plat_exit(int code) { ExitProcess((UINT)code); }
#endif
