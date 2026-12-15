/* SDL2 platform: window, OpenGL context, keys, game controllers, sound, clock.
   Used on Linux and the Steam Deck; it also builds on Windows (cmake -DDM_SDL=ON). */
#ifdef DM_SDL   /* the whole file: a build that compiles every runtime file without choosing gets the Win32 one */
#define SDL_MAIN_HANDLED
#include <SDL.h>
#define VK_NO_PROTOTYPES          /* the loader is opened at run time: nothing links against Vulkan */
#include "vulkan/vulkan.h"
#include <SDL_vulkan.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include "host.h"

static SDL_Window *win;
static SDL_GLContext glc;
static SDL_Renderer *ren;            /* only without OpenGL */
static int soft_max;                 /* its texture size limit (plat_soft_max_picture), 0 = not known */
static int is_vk;                    /* the window was made for Vulkan */
static SDL_Texture *tex; static int tex_w, tex_h, tex_smooth;
static SDL_GameController *pads[2];
static SDL_AudioDeviceID adev;

/* Every SDL call (start-up, events, OpenGL, shutdown) is made from the thread the game runs on,
   which outside Windows is not the process's first thread (see main.c). */
void plat_init(void) {
    SDL_SetMainReady();
    SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, "1");   /* a pad keeps working when the window is not focused, as XInput does */
    if (SDL_Init(SDL_INIT_VIDEO) != 0) { fprintf(stderr, "FATAL: SDL cannot start video: %s\n", SDL_GetError()); exit(1); }
    /* no sound device or no controller support is not a reason to stop */
    if (SDL_InitSubSystem(SDL_INIT_AUDIO) != 0) fprintf(stderr, "[audio] no sound: %s\n", SDL_GetError());
    if (SDL_InitSubSystem(SDL_INIT_GAMECONTROLLER) != 0) fprintf(stderr, "[input] no gamepad support: %s\n", SDL_GetError());
}

/* ------------------------------------------------------------ video --- */
void plat_surface_close(void) {
    if (ren) { if (tex) SDL_DestroyTexture(tex); tex = NULL; SDL_DestroyRenderer(ren); ren = NULL; }
    if (glc) { SDL_GL_DeleteContext(glc); glc = NULL; }
    if (win) { SDL_DestroyWindow(win); win = NULL; }
    if (is_vk) { SDL_Vulkan_UnloadLibrary(); is_vk = 0; }
}
static int gl_vsync_now;   /* the swap interval the current OpenGL context has */
void plat_gl_vsync(int on) {
    if (!glc || on == gl_vsync_now) return;
    if (SDL_GL_SetSwapInterval(on ? 1 : 0) == 0) gl_vsync_now = on;
    else { fprintf(stderr, "[video] OpenGL: the swap interval could not be set (%s)\n", SDL_GetError()); gl_vsync_now = on; }   /* asked once */
}
int plat_surface_open(int kind, int w, int h, const char *title) {
    plat_surface_close();
    if (kind == PLAT_SURF_GL) {
        SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);
        /* the picture is drawn with core OpenGL 3.3 (vertex buffers and shaders, nothing from the fixed pipeline) */
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3); SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 3);
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE);
        win = SDL_CreateWindow(title, SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, w, h, SDL_WINDOW_OPENGL | SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIDDEN);   /* shown by plat_surface_show */
        if (win) {
            glc = SDL_GL_CreateContext(win);
            if (glc) { SDL_GL_SetSwapInterval(0); gl_vsync_now = 0; return 1; }   /* pacing is done by host_frame, so do not also wait for the monitor (vsync: plat_gl_vsync) */
        }
        fprintf(stderr, "[video] no OpenGL (%s); drawing without it\n", SDL_GetError());
        plat_surface_close();
        return 0;
    }
    if (kind == PLAT_SURF_VK) {
        if (SDL_Vulkan_LoadLibrary(NULL) != 0) { fprintf(stderr, "[video] no Vulkan loader (%s)\n", SDL_GetError()); return 0; }
        is_vk = 1;
        win = SDL_CreateWindow(title, SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, w, h, SDL_WINDOW_VULKAN | SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIDDEN);
        if (!win) { fprintf(stderr, "[video] cannot open a Vulkan window: %s\n", SDL_GetError()); plat_surface_close(); return 0; }
        return 1;
    }
    if (kind != PLAT_SURF_SOFT) return 0;   /* a kind this platform does not know */
    SDL_GL_ResetAttributes();               /* nothing left over from a failed OpenGL attempt */
    win = SDL_CreateWindow(title, SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, w, h, SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIDDEN);
    if (!win) { fprintf(stderr, "[video] cannot open a window: %s\n", SDL_GetError()); return 0; }
    ren = SDL_CreateRenderer(win, -1, 0);
    if (!ren) { fprintf(stderr, "[video] cannot draw in the window: %s\n", SDL_GetError()); plat_surface_close(); return 0; }
    {   /* the picture is one streaming texture (plat_soft_present): no larger than the renderer allows */
        SDL_RendererInfo ri;
        soft_max = 0;
        if (SDL_GetRendererInfo(ren, &ri) == 0)
            soft_max = ri.max_texture_width && (!ri.max_texture_height || ri.max_texture_width < ri.max_texture_height) ? ri.max_texture_width : ri.max_texture_height;
    }
    return 1;
}
int plat_soft_max_picture(void) { return soft_max; }
void plat_surface_show(void) { if (win) SDL_ShowWindow(win); }
void *plat_vk_loader(void) { return is_vk ? (void *)SDL_Vulkan_GetVkGetInstanceProcAddr() : NULL; }
int plat_vk_extensions(const char **names, int max) {
    unsigned n = 0;
    if (!is_vk || !SDL_Vulkan_GetInstanceExtensions(win, &n, NULL) || n > (unsigned)max) return 0;
    return SDL_Vulkan_GetInstanceExtensions(win, &n, names) ? (int)n : 0;
}
int plat_vk_surface(void *instance, uint64_t *surface) {
    VkSurfaceKHR s = VK_NULL_HANDLE;
    if (!is_vk || !SDL_Vulkan_CreateSurface(win, (VkInstance)instance, &s)) return 0;
    *surface = (uint64_t)s;
    return 1;
}
void plat_set_title(const char *title) { SDL_SetWindowTitle(win, title); }
int plat_monitor_count(void) { return 0; }   /* the monitor setting is read on Windows only */
const char *plat_monitor_key(int i) { (void)i; return ""; }
int plat_clipboard_set(const char *utf8) { return SDL_SetClipboardText(utf8) == 0; }
#ifdef _WIN32
#include <windows.h>
#include <io.h>
#undef small   /* rpcndr.h (through windows.h) makes it a type: plat_pad_rumble below names a parameter so */
int plat_stderr_same(FILE *f) {   /* the same file: same volume and file index, of the file already opened */
    BY_HANDLE_FILE_INFORMATION a, b;
    HANDLE e = GetStdHandle(STD_ERROR_HANDLE), h = (HANDLE)_get_osfhandle(_fileno(f));
    if (!e || e == INVALID_HANDLE_VALUE || h == INVALID_HANDLE_VALUE || _fileno(f) == 2) return 0;   /* 2: stderr was closed */
    return GetFileInformationByHandle(e, &a) && GetFileInformationByHandle(h, &b) && a.dwVolumeSerialNumber == b.dwVolumeSerialNumber
           && a.nFileIndexHigh == b.nFileIndexHigh && a.nFileIndexLow == b.nFileIndexLow;
}
#else
#include <sys/stat.h>
int plat_stderr_same(FILE *f) {   /* the same file: same device and inode, of the file already opened */
    struct stat a, b;
    return fileno(f) != 2 && fstat(2, &a) == 0 && fstat(fileno(f), &b) == 0 && a.st_dev == b.st_dev && a.st_ino == b.st_ino;   /* 2: stderr was closed */
}
#endif
/* Steam Deck Game Mode runs every app inside gamescope, which shows one fullscreen window: start in fullscreen there. */
int plat_wants_fullscreen(void) { return getenv("SteamGamepadUI") != NULL || getenv("GAMESCOPE_WAYLAND_DISPLAY") != NULL; }
/* the pointer is hidden in fullscreen, except while the in-game menu is open */
static int fs_on, menu_cursor;
static void cursor_update(void) { SDL_ShowCursor(fs_on && !menu_cursor ? SDL_DISABLE : SDL_ENABLE); }
void plat_set_fullscreen(int on, int w, int h) {
    static int is_on;
    if (on == is_on) return;
    if (!on) SDL_SetWindowFullscreen(win, 0);
    else {
        SDL_DisplayMode want = { 0 }, got;
        int d = SDL_GetWindowDisplayIndex(win);
        want.w = w; want.h = h;
        /* a fullscreen resolution other than the desktop's: switch the display mode, if it has one that fits */
        if (w > 0 && d >= 0 && SDL_GetClosestDisplayMode(d, &want, &got) && SDL_SetWindowDisplayMode(win, &got) == 0
            && SDL_SetWindowFullscreen(win, SDL_WINDOW_FULLSCREEN) == 0) { }
        else {
            if (w > 0) fprintf(stderr, "[video] the display cannot switch to %dx%d; using the desktop resolution\n", w, h);
            SDL_SetWindowFullscreen(win, SDL_WINDOW_FULLSCREEN_DESKTOP);
        }
    }
    is_on = on;
    fs_on = on; cursor_update();
}
void plat_menu_cursor(int on) { menu_cursor = on; cursor_update(); }
void plat_client_size(int *w, int *h) {
    if (is_vk) SDL_Vulkan_GetDrawableSize(win, w, h);
    else if (glc) SDL_GL_GetDrawableSize(win, w, h);
    else if (SDL_GetRendererOutputSize(ren, w, h) != 0) SDL_GetWindowSize(win, w, h);
}
void plat_swap(void) { SDL_GL_SwapWindow(win); }
void *plat_gl_proc(const char *name) { return SDL_GL_GetProcAddress(name); }
void plat_soft_present(const uint32_t *fb, int fb_w, int fb_h, int cw, int ch, int w, int h, int smooth) {
    if (!ren) return;
    if (!tex || tex_w != fb_w || tex_h != fb_h || tex_smooth != smooth) {
        if (tex) SDL_DestroyTexture(tex);
        SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, smooth ? "1" : "0");
        tex = SDL_CreateTexture(ren, SDL_PIXELFORMAT_RGB888, SDL_TEXTUREACCESS_STREAMING, fb_w, fb_h);
        tex_w = fb_w; tex_h = fb_h; tex_smooth = smooth;
        if (!tex) return;
    }
    SDL_UpdateTexture(tex, NULL, fb, fb_w * 4);
    SDL_Rect dst = { (cw - w) / 2, (ch - h) / 2, w, h };
    SDL_SetRenderDrawColor(ren, 0, 0, 0, 255);
    SDL_RenderClear(ren);
    SDL_RenderCopy(ren, tex, NULL, &dst);
    SDL_RenderPresent(ren);
}

/* ------------------------------------------------------------ input --- */
static void pad_added(int device) {
    if (!SDL_IsGameController(device)) return;
    SDL_GameController *c = SDL_GameControllerOpen(device);
    if (!c) return;
    for (int i = 0; i < 2; i++) if (pads[i] == c) { SDL_GameControllerClose(c); return; }   /* already ours: opening again took a second reference */
    for (int i = 0; i < 2; i++) if (!pads[i]) { pads[i] = c; return; }
    SDL_GameControllerClose(c);   /* a third pad: not used */
}
static void pad_removed(SDL_JoystickID id) {
    for (int i = 0; i < 2; i++)
        if (pads[i] && SDL_JoystickInstanceID(SDL_GameControllerGetJoystick(pads[i])) == id) { SDL_GameControllerClose(pads[i]); pads[i] = NULL; }
}
static int mouse_buttons, mouse_wheel_acc;
static int mouse_pressed;   /* buttons that went down since the last plat_pump (the menu reads clicks from these) */
int plat_mouse_pressed(void) { return SDL_GetMouseFocus() == win && SDL_GetKeyboardFocus() == win ? mouse_pressed : 0; }
void plat_mouse(int *buttons, int *wheel) {
    /* the pointer over the window is not enough: a window behind others gets wheel and button events too */
    if (SDL_GetMouseFocus() != win || SDL_GetKeyboardFocus() != win) { *buttons = *wheel = 0; mouse_wheel_acc = 0; return; }
    *buttons = mouse_buttons; *wheel = mouse_wheel_acc;
    mouse_wheel_acc = 0;
}
int plat_focused(void) { return SDL_GetKeyboardFocus() == win; }
int plat_mouse_pos(int *x, int *y) {
    if (SDL_GetMouseFocus() != win || SDL_GetKeyboardFocus() != win) return 0;
    int mx, my, ww, wh, dw, dh;
    SDL_GetMouseState(&mx, &my); SDL_GetWindowSize(win, &ww, &wh); plat_client_size(&dw, &dh);
    if (ww <= 0 || wh <= 0 || mx < 0 || my < 0 || mx >= ww || my >= wh) return 0;
    *x = (int)((long long)mx * dw / ww); *y = (int)((long long)my * dh / wh);   /* a high-DPI window has more pixels than points */
    return 1;
}
#ifdef _WIN32   /* this front end can be built on Windows too (-DDM_SDL=ON), and rename() there fails when the target exists */
__declspec(dllimport) int __stdcall MoveFileExA(const char *from, const char *to, unsigned long flags);
int plat_replace_file(const char *from, const char *to) { return MoveFileExA(from, to, 1 | 8) != 0; }   /* REPLACE_EXISTING | WRITE_THROUGH */
#else
int plat_replace_file(const char *from, const char *to) { return rename(from, to) == 0; }   /* rename replaces in one step here */
#endif
/* A key that went down since the last plat_pump, even if it is already up again: a tap shorter than a frame is not lost */
static unsigned char tapped[SDL_NUM_SCANCODES];
void plat_pump(void) {
    SDL_Event e;
    memset(tapped, 0, sizeof tapped);   /* a tap counts until the next pump: one frame */
    mouse_pressed = 0;
    while (SDL_PollEvent(&e)) {
        switch (e.type) {
        case SDL_QUIT: host_quit(); break;
        case SDL_CONTROLLERDEVICEADDED: pad_added(e.cdevice.which); break;
        case SDL_CONTROLLERDEVICEREMOVED: pad_removed(e.cdevice.which); break;
        case SDL_KEYDOWN:
            if (e.key.repeat) break;
            if ((unsigned)e.key.keysym.scancode < SDL_NUM_SCANCODES) tapped[e.key.keysym.scancode] = 1;
            if (e.key.keysym.sym == SDLK_RETURN && (e.key.keysym.mod & KMOD_ALT)) host_hotkey(HOT_FULLSCREEN);
            break;
        case SDL_MOUSEBUTTONDOWN: case SDL_MOUSEBUTTONUP: {
            int bit = e.button.button == SDL_BUTTON_LEFT ? 1 : e.button.button == SDL_BUTTON_RIGHT ? 2 : e.button.button == SDL_BUTTON_MIDDLE ? 4
                    : e.button.button == SDL_BUTTON_X1 ? 8 : e.button.button == SDL_BUTTON_X2 ? 16 : 0;
            if (e.type == SDL_MOUSEBUTTONDOWN) { mouse_buttons |= bit; mouse_pressed |= bit; } else mouse_buttons &= ~bit;
            break;
        }
        case SDL_MOUSEWHEEL: mouse_wheel_acc += e.wheel.direction == SDL_MOUSEWHEEL_FLIPPED ? -e.wheel.y : e.wheel.y; break;
        case SDL_WINDOWEVENT:
            if (e.window.event == SDL_WINDOWEVENT_FOCUS_LOST || e.window.event == SDL_WINDOWEVENT_LEAVE) mouse_buttons = 0;
            if (e.window.event == SDL_WINDOWEVENT_FOCUS_LOST) { memset(tapped, 0, sizeof tapped); mouse_pressed = 0; }
            break;
        }
    }
}
static const SDL_Scancode sc_of[HK_COUNT - 256] = {
    [HK_UP - 256] = SDL_SCANCODE_UP, [HK_DOWN - 256] = SDL_SCANCODE_DOWN, [HK_LEFT - 256] = SDL_SCANCODE_LEFT, [HK_RIGHT - 256] = SDL_SCANCODE_RIGHT,
    [HK_ENTER - 256] = SDL_SCANCODE_RETURN, [HK_BACKSPACE - 256] = SDL_SCANCODE_BACKSPACE, [HK_TAB - 256] = SDL_SCANCODE_TAB,
    [HK_SPACE - 256] = SDL_SCANCODE_SPACE, [HK_LSHIFT - 256] = SDL_SCANCODE_LSHIFT, [HK_RSHIFT - 256] = SDL_SCANCODE_RSHIFT,
    [HK_LCTRL - 256] = SDL_SCANCODE_LCTRL, [HK_RCTRL - 256] = SDL_SCANCODE_RCTRL, [HK_LALT - 256] = SDL_SCANCODE_LALT, [HK_RALT - 256] = SDL_SCANCODE_RALT,
    [HK_COMMA - 256] = SDL_SCANCODE_COMMA, [HK_PERIOD - 256] = SDL_SCANCODE_PERIOD, [HK_SLASH - 256] = SDL_SCANCODE_SLASH,
    [HK_SEMICOLON - 256] = SDL_SCANCODE_SEMICOLON,
    [HK_NUM0 - 256] = SDL_SCANCODE_KP_0, [HK_NUM1 - 256] = SDL_SCANCODE_KP_1, [HK_NUM2 - 256] = SDL_SCANCODE_KP_2, [HK_NUM3 - 256] = SDL_SCANCODE_KP_3,
    [HK_NUM4 - 256] = SDL_SCANCODE_KP_4, [HK_NUM5 - 256] = SDL_SCANCODE_KP_5, [HK_NUM6 - 256] = SDL_SCANCODE_KP_6, [HK_NUM7 - 256] = SDL_SCANCODE_KP_7,
    [HK_NUM8 - 256] = SDL_SCANCODE_KP_8, [HK_NUM9 - 256] = SDL_SCANCODE_KP_9,
    [HK_ESCAPE - 256] = SDL_SCANCODE_ESCAPE, [HK_INSERT - 256] = SDL_SCANCODE_INSERT, [HK_DELETE - 256] = SDL_SCANCODE_DELETE,
    [HK_HOME - 256] = SDL_SCANCODE_HOME, [HK_END - 256] = SDL_SCANCODE_END, [HK_PAGEUP - 256] = SDL_SCANCODE_PAGEUP,
    [HK_PAGEDOWN - 256] = SDL_SCANCODE_PAGEDOWN, [HK_CAPSLOCK - 256] = SDL_SCANCODE_CAPSLOCK,
    [HK_MINUS - 256] = SDL_SCANCODE_MINUS, [HK_EQUALS - 256] = SDL_SCANCODE_EQUALS, [HK_LBRACKET - 256] = SDL_SCANCODE_LEFTBRACKET,
    [HK_RBRACKET - 256] = SDL_SCANCODE_RIGHTBRACKET, [HK_BACKSLASH - 256] = SDL_SCANCODE_BACKSLASH,
    [HK_QUOTE - 256] = SDL_SCANCODE_APOSTROPHE, [HK_GRAVE - 256] = SDL_SCANCODE_GRAVE,
    [HK_NUMADD - 256] = SDL_SCANCODE_KP_PLUS, [HK_NUMSUB - 256] = SDL_SCANCODE_KP_MINUS, [HK_NUMMUL - 256] = SDL_SCANCODE_KP_MULTIPLY,
    [HK_NUMDIV - 256] = SDL_SCANCODE_KP_DIVIDE, [HK_NUMDOT - 256] = SDL_SCANCODE_KP_PERIOD, [HK_NUMENTER - 256] = SDL_SCANCODE_KP_ENTER,
    [HK_F1 - 256] = SDL_SCANCODE_F1, [HK_F2 - 256] = SDL_SCANCODE_F2, [HK_F3 - 256] = SDL_SCANCODE_F3, [HK_F4 - 256] = SDL_SCANCODE_F4,
    [HK_F5 - 256] = SDL_SCANCODE_F5, [HK_F6 - 256] = SDL_SCANCODE_F6, [HK_F7 - 256] = SDL_SCANCODE_F7, [HK_F8 - 256] = SDL_SCANCODE_F8,
    [HK_F9 - 256] = SDL_SCANCODE_F9, [HK_F10 - 256] = SDL_SCANCODE_F10, [HK_F11 - 256] = SDL_SCANCODE_F11, [HK_F12 - 256] = SDL_SCANCODE_F12 };
int plat_key(int code) {
    if (SDL_GetKeyboardFocus() != win) return 0;
    SDL_Scancode sc = code < 256 ? SDL_GetScancodeFromKey((SDL_Keycode)tolower(code))   /* the key that types this letter or digit */
                    : code < HK_COUNT ? sc_of[code - 256] : SDL_SCANCODE_UNKNOWN;
    int n; const Uint8 *st = SDL_GetKeyboardState(&n);
    return sc != SDL_SCANCODE_UNKNOWN && (int)sc < n && (st[sc] || (g_tap_hold && tapped[sc]));
}
static int16_t flip(int v) { v = -v; return (int16_t)(v > 32767 ? 32767 : v); }   /* SDL sticks: +y is down */
int plat_pad_source(int n) {   /* the connection's own id, never reused: a pad put in the same place is another one */
    SDL_GameController *c = n >= 0 && n < 2 ? pads[n] : NULL;
    return c ? 1000 + (int)SDL_JoystickInstanceID(SDL_GameControllerGetJoystick(c)) : -1;
}
int plat_pad(int n, HostPad *p) {
    static const struct { SDL_GameControllerButton b; uint16_t bit; } map[] = {
        { SDL_CONTROLLER_BUTTON_DPAD_UP, HP_UP }, { SDL_CONTROLLER_BUTTON_DPAD_DOWN, HP_DOWN }, { SDL_CONTROLLER_BUTTON_DPAD_LEFT, HP_LEFT },
        { SDL_CONTROLLER_BUTTON_DPAD_RIGHT, HP_RIGHT }, { SDL_CONTROLLER_BUTTON_START, HP_START }, { SDL_CONTROLLER_BUTTON_BACK, HP_BACK },
        { SDL_CONTROLLER_BUTTON_LEFTSTICK, HP_LS }, { SDL_CONTROLLER_BUTTON_RIGHTSTICK, HP_RS }, { SDL_CONTROLLER_BUTTON_LEFTSHOULDER, HP_LB },
        { SDL_CONTROLLER_BUTTON_RIGHTSHOULDER, HP_RB }, { SDL_CONTROLLER_BUTTON_A, HP_A }, { SDL_CONTROLLER_BUTTON_B, HP_B },
        { SDL_CONTROLLER_BUTTON_X, HP_X }, { SDL_CONTROLLER_BUTTON_Y, HP_Y } };
    SDL_GameController *c = n >= 0 && n < 2 ? pads[n] : NULL;
    if (!c || !SDL_GameControllerGetAttached(c)) return 0;
    p->buttons = 0;
    for (size_t i = 0; i < sizeof map / sizeof *map; i++) if (SDL_GameControllerGetButton(c, map[i].b)) p->buttons |= map[i].bit;
    p->lt = (uint8_t)(SDL_GameControllerGetAxis(c, SDL_CONTROLLER_AXIS_TRIGGERLEFT) >> 7);
    p->rt = (uint8_t)(SDL_GameControllerGetAxis(c, SDL_CONTROLLER_AXIS_TRIGGERRIGHT) >> 7);
    p->lx = SDL_GameControllerGetAxis(c, SDL_CONTROLLER_AXIS_LEFTX); p->ly = flip(SDL_GameControllerGetAxis(c, SDL_CONTROLLER_AXIS_LEFTY));
    p->rx = SDL_GameControllerGetAxis(c, SDL_CONTROLLER_AXIS_RIGHTX); p->ry = flip(SDL_GameControllerGetAxis(c, SDL_CONTROLLER_AXIS_RIGHTY));
    return 1;
}
void plat_pad_rumble(int n, uint16_t large, uint16_t small) {
    /* the host only calls on a change, so ask for a long time; zero strengths stop it */
    if (n >= 0 && n < 2 && pads[n]) SDL_GameControllerRumble(pads[n], large, small, 60000);
}

/* ------------------------------------------------------------ audio --- */
/* The game produces 735 sound frames per video frame, and video frames are paced at 59.94 Hz, so sound arrives
   at 44056 frames a second against the sound device's 44100. Left alone, the device slowly empties its queue and
   every pass through empty is a click. So: build up a cushion before starting, then steer the queue toward that
   level by stretching or squeezing each block a few frames (linear interpolation, far quieter than a gap). */
#define AQ_TARGET 3072   /* frames the queue is steered toward; the device starts once it is reached */
#define AQ_GAIN 128      /* frames of queue error per frame of correction */
#define AQ_STEP 12       /* the most a block is stretched or squeezed (1.6%) */
#define AQ_MAX 8192      /* above this the block is dropped: the device is far behind (as much as the Win32 host buffers) */
static int audio_started;
void plat_audio_init(void) {
    SDL_AudioSpec want = { 0 }, have;
    want.freq = 44100; want.format = AUDIO_S16SYS; want.channels = 2; want.samples = 1024;
    adev = SDL_OpenAudioDevice(NULL, 0, &want, &have, 0);   /* 0: SDL converts if the device wants another format */
    if (!adev) { fprintf(stderr, "[audio] no sound: %s\n", SDL_GetError()); return; }
    /* the device stays paused until the cushion is there (plat_audio_push starts it) */
}
void plat_audio_push(const int16_t *lr, int frames) {
    static int16_t out[(4096 + AQ_STEP) * 2];
    static unsigned underruns, pushes;
    if (!adev || frames <= 0 || frames > 4096) return;
    pushes++;
    int q = (int)(SDL_GetQueuedAudioSize(adev) / 4);
    static double last_ms;
    double now_ms = plat_now_ms();
    if (audio_started && q == 0) {   /* ran dry (slow frames or a sound-server stall): one clean gap while the cushion is rebuilt, not a train of clicks */
        if (pushes > 120 && underruns++ < 20)
            fprintf(stderr, "[audio] underrun %u at block %u: %d frames, %.1f ms since the last block\n", underruns, pushes, frames, now_ms - last_ms);
        audio_started = 0;
        SDL_PauseAudioDevice(adev, 1);
    }
    last_ms = now_ms;
    if (q > AQ_MAX) return;   /* device is far behind: drop */
    int d = audio_started ? (AQ_TARGET - q) / AQ_GAIN : 0;   /* no steering while the cushion is being built */
    d = d > AQ_STEP ? AQ_STEP : d < -AQ_STEP ? -AQ_STEP : d;
    int m = frames + d;
    if (frames < 2 + AQ_STEP) d = m = frames;   /* a block this short is queued as it is (also keeps m >= 2 below) */
    if (m == frames) { SDL_QueueAudio(adev, lr, (Uint32)frames * 4); m = frames; }
    else {    /* resample frames -> m by linear interpolation, end to end */
        for (int i = 0; i < m; i++) {
            int64_t pos = (int64_t)i * (frames - 1) * 256 / (m - 1);
            int a = (int)(pos >> 8), f = (int)(pos & 255), b = a + 1 < frames ? a + 1 : a;
            for (int c = 0; c < 2; c++) out[i * 2 + c] = (int16_t)((lr[a * 2 + c] * (256 - f) + lr[b * 2 + c] * f) >> 8);
        }
        SDL_QueueAudio(adev, out, (Uint32)m * 4);
    }
    if (!audio_started && q + m >= AQ_TARGET) { audio_started = 1; SDL_PauseAudioDevice(adev, 0); }
}

/* ------------------------------------------------------------- misc --- */
double plat_now_ms(void) { return (double)SDL_GetPerformanceCounter() * 1000.0 / (double)SDL_GetPerformanceFrequency(); }
void plat_sleep_ms(int ms) { SDL_Delay((Uint32)ms); }
void plat_message(const char *text) { SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "dmrecomp", text, win); }
/* The sound device is not closed here. Closing it waits for SDL's sound thread, and that wait did not end in one case: SDL
   2.0.20 on PulseAudio under WSLg, after some minutes of --turbo (which sends no sound, so the device sits idle). The game then
   stayed alive, without its picture, until it was killed. At normal speed the same build ended as it should, and with
   SDL_AUDIODRIVER=dummy too; whether the sound server or SDL's PulseAudio code is at fault is not known. So: rumble is
   stopped and the pads are closed (which is what stops it for good), the window and the display mode are given back, and the
   process leaves through _Exit, not exit: exit would run the libraries' own clean-up while the sound thread is still
   there. Output is flushed here because _Exit does not do it. Nothing else is written when the game ends. */
void plat_exit(int code) {
    if (adev) SDL_PauseAudioDevice(adev, 1);
    for (int i = 0; i < 2; i++) if (pads[i]) { SDL_GameControllerRumble(pads[i], 0, 0, 0); SDL_GameControllerClose(pads[i]); pads[i] = NULL; }
    SDL_QuitSubSystem(SDL_INIT_GAMECONTROLLER);
    SDL_QuitSubSystem(SDL_INIT_VIDEO);
    fflush(NULL);
    _Exit(code);
}
#endif
