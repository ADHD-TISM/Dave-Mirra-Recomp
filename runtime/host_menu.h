/* The in-game menu: part of host_common.c (included once, after present and save_png), kept apart for its size.
   The menu key (key_menu, Escape unless changed) or the gamepad controls of pad_menu (Back + Start unless changed) open it. While it is open the
   game stands still: host_frame does not return, so no guest code runs, no sound is made and no game time passes. The
   menu is drawn by the CPU into its own 640x480 picture, over a darkened copy of the game's last frame, and shown through
   the backend's ordinary CPU-picture path, so it looks the same under Vulkan, OpenGL and the software stretch, with the
   GPU renderer or without. A setting changed here takes effect at once and is written to dmrecomp.ini at once too (the
   window can be closed with the menu open): only its own line is replaced, the rest of the file is kept. */
#include "font8x8.h"
#include <time.h>

#define MENU_W 640
#define MENU_H 480
static u32 *menu_bg, *menu_px;      /* the darkened game picture, and the picture shown */

/* Replace the line "name = ..." in the settings file, or add it; every other line is kept as it is. A second line with the
   same name is dropped: the game reads the file top to bottom, so that one would win at the next start. The new text is
   written beside the file and then takes its place in one step (plat_replace_file), so there is no moment without a
   settings file; when the old file cannot be read through, it is left alone. */
static void config_store(const char *name, const char *val) {
    if (!config_path[0]) return;
    char tmp[530]; snprintf(tmp, sizeof tmp, "%s.new", config_path);
    errno = 0;
    FILE *in = fopen(config_path, "r");
    if (!in && errno != ENOENT) { fprintf(stderr, "[menu] could not read %s; %s is not saved\n", log_path(config_path), name); return; }
    FILE *out = fopen(tmp, "w");
    if (!out) { if (in) fclose(in); return; }
    char line[512]; int done = 0, line_start = 1, ends_nl = 1;
    while (in && fgets(line, sizeof line, in)) {
        size_t len = strlen(line);
        if (line_start) {
            char key[64]; const char *q = line; size_t k = 0;
            while (*q == ' ' || *q == '\t') q++;
            while (*q && *q != '=' && *q != ' ' && *q != '\t' && *q != '\n' && k < sizeof key - 1) key[k++] = *q++;
            key[k] = 0;
            while (*q == ' ' || *q == '\t') q++;
            if (*q == '=' && !_stricmp(key, name)) {
                if (!done) fprintf(out, "%s = %s\n", name, val);
                done = 1;
                while (len && line[len - 1] != '\n' && fgets(line, sizeof line, in)) len = strlen(line);   /* the rest of a very long line */
                line_start = ends_nl = 1;
                continue;
            }
        }
        fputs(line, out);
        line_start = ends_nl = len && line[len - 1] == '\n';
    }
    int bad = in && ferror(in);
    if (!done) fprintf(out, "%s%s = %s\n", ends_nl ? "" : "\n", name, val);
    if (in) fclose(in);
    if (fclose(out) != 0 || bad || !plat_replace_file(tmp, config_path)) {   /* a full disk, a read error: the old file stays */
        remove(tmp);
        fprintf(stderr, "[menu] could not write %s; %s is not saved\n", log_path(config_path), name);
    }
}

/* ---- drawing ---- */
static void menu_fill(int x, int y, int w, int h, u32 col) {
    for (int yy = y < 0 ? 0 : y; yy < y + h && yy < MENU_H; yy++)
        for (int xx = x < 0 ? 0 : x; xx < x + w && xx < MENU_W; xx++) menu_px[yy * MENU_W + xx] = col;
}
static void menu_text(int x, int y, int sc, const char *s, u32 col) {   /* sc: pixels per font dot */
    for (; *s; s++, x += 8 * sc) {
        unsigned c = (unsigned char)*s;
        if (c < 32 || c > 126) c = '?';
        const unsigned char *g = font8x8[c - 32];
        for (int r = 0; r < 8; r++) for (int b = 0; b < 8; b++) if (g[r] >> b & 1) menu_fill(x + b * sc, y + r * sc, sc, sc, col);
    }
}

/* ---- the entries ---- */
/* Controls page: one row per console button (its pad bit, its name in the settings file), in the order a pad shows them.
   L3 and R3 have no key setting (key_opts), only a gamepad control. */
static const struct { int bit; const char *label, *name; } menu_ctl[16] = {
    { 4, "Up", "up" }, { 6, "Down", "down" }, { 7, "Left", "left" }, { 5, "Right", "right" },
    { 14, "Cross", "cross" }, { 13, "Circle", "circle" }, { 15, "Square", "square" }, { 12, "Triangle", "triangle" },
    { 10, "L1", "l1" }, { 11, "R1", "r1" }, { 8, "L2", "l2" }, { 9, "R2", "r2" }, { 1, "L3", "l3" }, { 2, "R3", "r3" },
    { 3, "Start", "start" }, { 0, "Select", "select" } };
enum { MI_RESUME, MI_SCALE, MI_FILTER, MI_ASPECT, MI_FSR, MI_WIDE, MI_FULL, MI_VOLUME, MI_RUMBLE, MI_REVERT, MI_RESET, MI_CARD,
       MI_LOGS, MI_EXIT, MI_MORE, MI_BACK, MI_CONTROLS, MI_CTL_DEF, MI_VSYNC, MI_COPYLOG, MI_ABOUT, MI_MONITOR, MI_CTL0, MI_COUNT = MI_CTL0 + 16 };
#define MI_IS_CTL(i) ((i) >= MI_CTL0 && (i) < MI_CTL0 + 16)
static const char *const menu_names[MI_COUNT] = { "Resume", "Internal resolution", "Picture filter", "Aspect ratio", "FSR upscaler",
                                                  "Widescreen", "Fullscreen", "Volume", "Rumble", "Undo changes", "Reset to defaults",
                                                  "Card backup", "Open log folder", "Exit game", "More...", "Back", "Controls",
                                                  "Default controls", "VSync", "Copy log", "About", "Monitor" };   /* the controls rows: menu_ctl */
/* a gamepad control as the menu shows it: always the PlayStation name, whatever pad is attached (the settings file keeps
   xnames, the Xbox-style spelling) */
static const char *const menu_pad_names[] = { "none", "Cross", "Circle", "Square", "Triangle", "L1", "R1", "L2", "R2", "Start",
                                              "Select", "L3", "R3", "Up", "Down", "Left", "Right" };
_Static_assert(sizeof menu_pad_names == sizeof xnames, "one shown name per gamepad control");
static const char *pad_label(int k) { return menu_pad_names[k]; }
static const char *menu_name(int i) { return MI_IS_CTL(i) ? menu_ctl[i - MI_CTL0].label : menu_names[i]; }
/* Pages: the settings, the rest, the controls. Exit game stays the last entry of the first page (tools/golden.py reaches
   it with one Up from Resume); Triangle on a later page goes back one. A page longer than MENU_ROWS scrolls. */
static const int menu_page1[] = { MI_RESUME, MI_SCALE, MI_FILTER, MI_ASPECT, MI_FSR, MI_WIDE, MI_FULL, MI_VOLUME, MI_RUMBLE, MI_MORE, MI_EXIT };
static const int menu_page2[] = { MI_REVERT, MI_RESET, MI_VSYNC, MI_MONITOR, MI_CARD, MI_CONTROLS, MI_LOGS, MI_COPYLOG, MI_ABOUT, MI_BACK };   /* Undo first, as before VSync */
static const int menu_page3[] = { MI_CTL0, MI_CTL0 + 1, MI_CTL0 + 2, MI_CTL0 + 3, MI_CTL0 + 4, MI_CTL0 + 5, MI_CTL0 + 6, MI_CTL0 + 7,
                                  MI_CTL0 + 8, MI_CTL0 + 9, MI_CTL0 + 10, MI_CTL0 + 11, MI_CTL0 + 12, MI_CTL0 + 13, MI_CTL0 + 14,
                                  MI_CTL0 + 15, MI_CTL_DEF, MI_BACK };
static const int menu_page4[] = { MI_BACK };   /* About: the text is drawn under it (menu_about) */
static const struct { const char *title; const int *item; int n, up, from; } menu_pages[4] = {   /* up: the page Back goes to, from: the entry there */
    { "GAME MENU", menu_page1, (int)(sizeof menu_page1 / sizeof *menu_page1), -1, 0 },
    { "MORE", menu_page2, (int)(sizeof menu_page2 / sizeof *menu_page2), 0, MI_MORE },
    { "CONTROLS", menu_page3, (int)(sizeof menu_page3 / sizeof *menu_page3), 1, MI_CONTROLS },
    { "ABOUT", menu_page4, 1, 1, MI_ABOUT } };
#define MENU_ABOUT_PAGE 3
/* the About page: the version, this program's licence and the third-party parts (THIRD_PARTY_LICENSES.md); NULL is
   the version line. At most 56 characters a line. */
extern char g_version[33];
static const char *const menu_about[] = {
    GAME_NAME,   /* 39 characters for Maximum Remix */
    NULL,
    "",
    "This program's own code: MIT licence.",
    "No game data is shipped: the game is built from",
    "your own disc.",
    "",
    "Third-party code:",
#ifdef _WIN32
    "SDL 2 (SDL2.dll, gamepads): zlib licence",
#else
    "SDL 2 (window, sound, gamepads): zlib licence",
#endif
    "AMD FidelityFX Super Resolution 1: MIT, (c) 2021 AMD",
    "Vulkan headers: MIT, (c) The Khronos Group",
    "Achievements: Recomp Achievements, rcheevos, cJSON",
#ifdef _WIN32
    "MinGW-w64 runtime (built into the game)",
#endif
    "",
    "The list with each licence: THIRD_PARTY_LICENSES.md",
    "in the project's source (downloaded by the launcher).",
};
#define MENU_ROWS 11
static int menu_top;   /* the first row shown of a page that scrolls (menu_draw keeps the chosen one in view) */

/* the keys and the gamepad control of a console button, and their settings lines */
static const char *menu_key_opt(int bit) {   /* "key_cross", or NULL for L3 / R3 */
    for (int i = 0; key_opts[i].name; i++) if (key_opts[i].bit == bit) return key_opts[i].name;
    return NULL;
}
static void menu_keys_text(int bit, char *t, size_t n) {   /* "z, k" or "none" */
    t[0] = 0;
    for (int j = 0; j < MAXKEYS && keymap[bit][j]; j++) {
        size_t l = strlen(t); snprintf(t + l, n - l, "%s%s", j ? ", " : "", key_label(keymap[bit][j]));
    }
    if (!t[0]) snprintf(t, n, "none");
}
static void menu_store_keys(int bit) {
    const char *o = menu_key_opt(bit); if (!o) return;
    char t[64]; menu_keys_text(bit, t, sizeof t); config_store(o, t);
}
static void menu_store_pad(int bit) {
    for (int i = 0; pad_opts[i].name; i++) if (pad_opts[i].bit == bit) config_store(pad_opts[i].name, xnames[padmap[bit]]);
}
/* Card backup: the backups there are (bios.c keeps 3 per card), chosen with Left / Right, restored with Cross twice */
int host_card_backup(int slot, int k, long long *when); int host_card_restore(int slot, int k); const char *host_card_path(int slot);
static struct { int slot, k; long long when; } menu_cards[6]; static int menu_ncards, menu_card_at, menu_card_armed;
static double menu_card_armed_at;   /* when the restore question was asked (plat_now_ms) */
static void menu_cards_scan(void) {
    menu_ncards = 0; menu_card_at = 0; menu_card_armed = 0;
    for (int s = 0; s < 2; s++) for (int k = 1; k <= 3; k++) {
        long long w;
        if (host_card_backup(s, k, &w)) { menu_cards[menu_ncards].slot = s; menu_cards[menu_ncards].k = k; menu_cards[menu_ncards].when = w; menu_ncards++; }
    }
}
int crash_open_folder(void);   /* crash.c: the game folder (logs, crash reports) in the file browser */
/* Copy log: the end of this run's log (last-run.log in the game folder, which the launcher writes, and only when it is
   this process's stderr), 1 MB at most from a line start, onto the clipboard for a bug report. -> 1 copied (*bytes),
   0 no log file of this run, -1 empty, -2 could not copy */
static int menu_copy_log(size_t *bytes) {
    struct stat st;   /* a plain file only: opening a pipe of that name could wait for ever */
    if (stat("last-run.log", &st) != 0 || !S_ISREG(st.st_mode)) return 0;
    FILE *f = fopen("last-run.log", "rb");
    if (!f) return 0;
    if (!plat_stderr_same(f)) { fclose(f); return 0; }   /* only this run's own log: an older one would go into a report unseen */
    const long cap = 1L << 20, cap_bytes_max = cap;
    long size = fseek(f, 0, SEEK_END) == 0 ? ftell(f) : -1;
    if (size < 0) { fclose(f); return -2; }
    int cut = size > cap;
    long from = cut ? size - cap - 1 : 0;   /* one byte more: is the cut at a line start? */
    char *buf = malloc((size_t)(size - from) + 1);
    size_t got = buf && fseek(f, from, SEEK_SET) == 0 ? fread(buf, 1, (size_t)(size - from), f) : 0;
    fclose(f);
    if (!buf) return -2;
    for (size_t k = 0; k < got; k++) if (!buf[k]) buf[k] = ' ';   /* a NUL would end the text early */
    buf[got] = 0;
    char *s = buf;
    if (cut && got) {   /* start at a whole line: right after the cut if it is a line start, else after the next newline */
        s = buf + 1;
        if (buf[0] != '\n') {
            char *nl = strchr(s, '\n');
            if (nl) s = nl + 1;
            else while (*s && ((unsigned char)*s & 0xc0) == 0x80) s++;   /* one long line: not mid-character */
        }
    }
    if (!*s) { free(buf); return -1; }   /* nothing to copy: the clipboard is left as it is */
    /* the user's folder as %USERPROFILE% / $HOME (logpriv.c), also in lines written before it was replaced or by the
       launcher; the tag can be longer than the folder, so the text is cut back to 1 MB from a line start */
    size_t rcap = strlen(s) * 7 + 64;   /* the tag (13 bytes) over the shortest folder logpriv.c takes (2 bytes, \\a) */
    char *red = malloc(rcap);
    if (!red) { free(buf); return -2; }
    size_t rn = log_redact(s, red, rcap);
    free(buf);
    char *t = red;
    if (rn > (size_t)cap_bytes_max) {
        t = red + (rn - (size_t)cap_bytes_max);
        if (t[-1] != '\n') { char *nl = strchr(t, '\n'); t = nl ? nl + 1 : t; }   /* a cut at a line start keeps that line */
        while (*t && ((unsigned char)*t & 0xc0) == 0x80) t++;   /* not mid-character */
    }
    if (!*t) { free(red); return -1; }
    *bytes = strlen(t);
    int ok = plat_clipboard_set(t);
    free(red);
    return ok ? 1 : -2;
}
static const struct { double ratio; const char *name; } menu_wide[] = { { 0, "off" }, { 16.0 / 10, "16:10" }, { 16.0 / 9, "16:9" }, { 21.0 / 9, "21:9" },
                                                                        { 32.0 / 9, "32:9" } };   /* narrow to wide */
#define NWIDE ((int)(sizeof menu_wide / sizeof *menu_wide))
static int menu_wide_at(void) {   /* which of the shapes is set; -1 for one typed into the settings file */
    for (int i = 0; i < NWIDE; i++) if (fabs(ws_ratio - menu_wide[i].ratio) < 0.005) return i;
    return -1;
}
/* the entry's value as shown, and (ini) as the settings file spells it; "" for an entry without a value */
static const char *menu_value(int item, int ini) {
    switch (item) {
    case MI_SCALE:   /* short: the label is long */
        if (!g_gpu_scale) return "match";   /* the scale it gives is in the window title */
        return g_gpu_scale == 1 ? (ini ? "1" : "1x") : g_gpu_scale == 2 ? (ini ? "2" : "2x") : g_gpu_scale == 4 ? (ini ? "4" : "4x") : (ini ? "8" : "8x");
    case MI_FILTER: return g_filter == 2 ? (ini ? "sharp-bilinear" : "sharp-bl")   /* short: "Picture filter" leaves 9 letters */ : g_filter ? "smooth" : ini ? "nearest" : "sharp";
    case MI_ASPECT: return g_aspect ? "stretch" : "4:3";
    case MI_FSR: return g_upscale ? (ini ? "fsr" : "on") : "off";
    case MI_WIDE: { int i = menu_wide_at(); return i < 0 ? "custom" : menu_wide[i].name; }
    case MI_FULL: return g_fullscreen ? (ini ? "1" : "on") : (ini ? "0" : "off");
    case MI_VOLUME: { static char t[8]; snprintf(t, sizeof t, ini ? "%d" : "%d%%", g_volume); return t; }
    case MI_RUMBLE: return g_rumble ? (ini ? "1" : "on") : (ini ? "0" : "off");
    case MI_VSYNC: return g_vsync ? (ini ? "1" : "on") : (ini ? "0" : "off");
    case MI_MONITOR: {   /* the name as the file has it; shown cut to 16 letters (the row's room) */
        if (ini) return g_monitor;
        static char t[24];
        const char *h = strrchr(g_monitor, '#');   /* "Name#2": the number stays when the name is cut */
        size_t keep = h && strlen(h) <= 4 && strlen(g_monitor) > 16 ? 16 - strlen(h) : 16;
        snprintf(t, sizeof t, "%.*s", (int)keep, g_monitor);
        size_t k = strlen(t);
        while (k > 0 && ((unsigned char)g_monitor[k] & 0xc0) == 0x80) t[--k] = 0;   /* the cut is not inside a character */
        if (keep < 16) snprintf(t + k, sizeof t - k, "%s", h);
        return t;
    }
    case MI_CARD: {
        if (!menu_ncards) return "none";
        static char t[32]; snprintf(t, sizeof t, "card %d #%d", menu_cards[menu_card_at].slot + 1, menu_cards[menu_card_at].k);
        return t;
    }
    }
    if (MI_IS_CTL(item)) {   /* the first key (a long name cut to 9 letters) and the gamepad control */
        int bit = menu_ctl[item - MI_CTL0].bit;
        static char t[40];
        const char *k = !menu_key_opt(bit) ? "-" : keymap[bit][0] ? key_label(keymap[bit][0]) : "none";
        snprintf(t, sizeof t, "%.9s%s  %s", k, keymap[bit][0] && keymap[bit][1] ? "+" : "", pad_label(padmap[bit]));
        return t;
    }
    return "";
}
static const char *const menu_ini[MI_COUNT] = { [MI_SCALE] = "scale", [MI_FILTER] = "filter", [MI_ASPECT] = "aspect", [MI_FSR] = "upscale",
                                                [MI_WIDE] = "widescreen", [MI_FULL] = "fullscreen", [MI_VOLUME] = "volume", [MI_RUMBLE] = "rumble",
                                                [MI_VSYNC] = "vsync", [MI_MONITOR] = "monitor" };

/* Undo changes and Reset to defaults: the menu's own settings, as a set. Undo goes back to what they were when the menu
   was opened (also after a Reset); Reset gives the values a new settings file has (config_write_default). Settings the
   menu does not show are not touched. Each one that changes is applied as its own entry would and saved at once. */
typedef struct { int scale, filter, aspect, upscale, full, volume, rumble; double wide; int vsync; char monitor[64]; } MenuSet;
static void menu_get(MenuSet *s) {
    s->scale = g_gpu_scale; s->filter = g_filter; s->aspect = g_aspect; s->upscale = g_upscale; s->full = g_fullscreen;
    s->volume = g_volume; s->rumble = g_rumble; s->wide = ws_ratio; s->vsync = g_vsync;
    snprintf(s->monitor, sizeof s->monitor, "%s", g_monitor);
}
static const MenuSet menu_defaults = { 1, 0, 0, 0, 0, 100, 1, 0, 0, "auto" };
/* the controls as a set, for Undo changes (to when the menu opened) and Default controls (keymap_def, padmap_def) */
typedef struct { int keys[16][MAXKEYS], pad[16]; } MenuCtl;
static void menu_ctl_get(MenuCtl *c) { memcpy(c->keys, keymap, sizeof keymap); memcpy(c->pad, padmap, sizeof padmap); }
static int menu_ctl_put(const int keys[16][MAXKEYS], const int pad[16]) {   /* -> how many buttons changed */
    int n = 0;
    for (int b = 0; b < 16; b++) {
        int ch = 0;
        if (memcmp(keymap[b], keys[b], sizeof keymap[b])) { memcpy(keymap[b], keys[b], sizeof keymap[b]); menu_store_keys(b); ch = 1; }
        if (padmap[b] != pad[b]) { padmap[b] = pad[b]; menu_store_pad(b); ch = 1; }
        n += ch;
    }
    return n;
}
static int menu_put(const MenuSet *s) {   /* -> how many settings changed */
    MenuSet now; menu_get(&now);
    int n = 0;
#define MENU_PUT(field, item, apply) if (now.field != s->field) { apply; config_store(menu_ini[item], menu_value(item, 1)); n++; }
    MENU_PUT(filter, MI_FILTER, g_filter = s->filter)
    MENU_PUT(aspect, MI_ASPECT, g_aspect = s->aspect)
    MENU_PUT(upscale, MI_FSR, g_upscale = s->upscale)
    if (now.wide != s->wide) {   /* a shape typed into the file shows as "custom": it is written back as a:b */
        ws_ratio = s->wide; n++;
        char t[24]; snprintf(t, sizeof t, "%s", menu_value(MI_WIDE, 1));
        /* the shape as it was typed comes first: 2001:1001 has no a:b with b <= 1000, and 1777:1000 would show (and be
           written) as the 16:9 it is close to */
        if (ws_ratio > 0 && ws_text[0] && ws_text_ratio == ws_ratio)
            snprintf(t, sizeof t, "%s", ws_text);
        else if (!strcmp(t, "custom"))
            for (int b = 1; b <= 1000; b++) { double a = ws_ratio * b; if (fabs(a - floor(a + 0.5)) < 1e-6) { snprintf(t, sizeof t, "%d:%d", (int)floor(a + 0.5), b); break; } }
        if (strcmp(t, "custom")) config_store("widescreen", t);
    }
    MENU_PUT(full, MI_FULL, set_fullscreen(s->full))
    MENU_PUT(volume, MI_VOLUME, g_volume = s->volume)
    MENU_PUT(rumble, MI_RUMBLE, g_rumble = s->rumble)
    MENU_PUT(vsync, MI_VSYNC, g_vsync = s->vsync)
    if (strcmp(now.monitor, s->monitor)) {   /* a name typed into the file comes back as it was */
        snprintf(g_monitor, sizeof g_monitor, "%s", s->monitor); config_store("monitor", g_monitor); n++;
    }
    MENU_PUT(scale, MI_SCALE, (g_gpu_scale = s->scale, scale_apply()))   /* last: match goes by the window as fullscreen left it */
#undef MENU_PUT
    if (n) show_settings();
    return n;
}
static char menu_note[64];   /* a line under the entries after Undo or Reset, until the next change */
static void menu_change(int item, int dir) {   /* dir: +1 the next value, -1 the one before */
    switch (item) {
    case MI_SCALE: {
        g_gpu_scale = scale_step(g_gpu_scale, dir); scale_apply(); break;
    }
    case MI_FILTER: g_filter = (g_filter + dir + 3) % 3; break;   /* nearest, smooth, sharp bilinear */
    case MI_ASPECT: g_aspect = !g_aspect; break;
    case MI_FSR: g_upscale = !g_upscale; break;
    case MI_WIDE: {
        int i = menu_wide_at();
        if (i >= 0) i = (i + dir + NWIDE) % NWIDE;
        else {   /* a shape typed into the settings file: the nearest of ours on the side asked for, else off */
            i = 0;
            for (int k = 1; k < NWIDE; k++) {
                double d = (menu_wide[k].ratio - ws_ratio) * dir;
                if (d > 0 && (!i || d < (menu_wide[i].ratio - ws_ratio) * dir)) i = k;
            }
        }
        ws_ratio = menu_wide[i].ratio; break;
    }
    case MI_FULL: set_fullscreen(!g_fullscreen); break;
    case MI_VOLUME: {   /* steps of 10, stopping at the ends; a value between steps goes to the next step first */
        int v = dir > 0 ? (g_volume / 10 + 1) * 10 : ((g_volume + 9) / 10 - 1) * 10;
        g_volume = v < 0 ? 0 : v > 100 ? 100 : v; break;
    }
    case MI_RUMBLE: g_rumble = !g_rumble; break;
    case MI_MONITOR: {   /* auto, primary, then the monitors found when the window opened; used from the next start */
        int n = 2 + plat_monitor_count(), at = -1;
        for (int i = 0; i < n && at < 0; i++) if (!_stricmp(g_monitor, i == 0 ? "auto" : i == 1 ? "primary" : plat_monitor_key(i - 2))) at = i;
        at = at < 0 ? (dir > 0 ? 0 : n - 1) : (at + dir + n) % n;   /* a name typed into the file: the list's first or last */
        snprintf(g_monitor, sizeof g_monitor, "%s", at == 0 ? "auto" : at == 1 ? "primary" : plat_monitor_key(at - 2));
        snprintf(menu_note, sizeof menu_note, "%s", plat_monitor_count() ? "The game opens on this monitor from its next start."
                 : "Windows only: elsewhere the system places the window.");
        break;
    }
    case MI_VSYNC: g_vsync = !g_vsync; break;   /* the next frame's present picks it up (gfx_vk.c vk_pmode, plat_gl_vsync) */
    }
    show_settings();
}

/* the menu's box and its entry rows, shared by the drawing and the pointer: row i's text is at MENU_ROW_Y(i), and its
   highlight bar is MENU_BAR_H high from MENU_BAR_UP pixels above that, MENU_BAR_X in from each side of the box */
enum { MENU_PX = 72, MENU_PY = 44, MENU_PW = MENU_W - 144, MENU_PH = MENU_H - 88,
       MENU_ROW_STEP = 25, MENU_BAR_H = 24, MENU_BAR_X = 12, MENU_BAR_UP = 4 };
#define MENU_ROW_Y(i) (MENU_PY + 56 + (i) * MENU_ROW_STEP)   /* up to 11 rows above the 3 lines of help */
static void menu_draw(int page, int sel) {   /* sel: the chosen entry (an MI_ number) */
    memcpy(menu_px, menu_bg, (size_t)MENU_W * MENU_H * 4);
    const int px = MENU_PX, py = MENU_PY, pw = MENU_PW, ph = MENU_PH;
    menu_fill(px - 2, py - 2, pw + 4, ph + 4, 0x5a7fb8);
    menu_fill(px, py, pw, ph, 0x10161f);
    const char *title = menu_pages[page].title;
    menu_text((MENU_W - (int)strlen(title) * 16) / 2, py + 14, 2, title, 0xffffff);
    menu_fill(px + 16, py + 40, pw - 32, 2, 0x5a7fb8);
    int n = menu_pages[page].n, at = 0;   /* a long page shows MENU_ROWS rows around the chosen one */
    while (at < n && menu_pages[page].item[at] != sel) at++;
    if (n <= MENU_ROWS) menu_top = 0;
    else {
        if (at < menu_top) menu_top = at;
        if (at >= menu_top + MENU_ROWS) menu_top = at - MENU_ROWS + 1;
        if (menu_top > n - MENU_ROWS) menu_top = n - MENU_ROWS;
        if (menu_top > 0) menu_text(px + pw - 10, MENU_ROW_Y(0) - 2, 1, "^", 0x8fd0ff);   /* more above, at the box's edge */
        if (menu_top + MENU_ROWS < n) menu_text(px + pw - 10, MENU_ROW_Y(MENU_ROWS - 1) + 10, 1, "v", 0x8fd0ff);   /* more below */
    }
    if (page == MENU_ABOUT_PAGE)   /* the text, under the Back row */
        for (int k = 0; k < (int)(sizeof menu_about / sizeof *menu_about); k++) {
            char ver[64]; snprintf(ver, sizeof ver, "Static recompilation, %s", g_version[0] ? g_version : "developer build");
            const char *line = menu_about[k] ? menu_about[k] : ver;
            menu_text(px + 24, MENU_ROW_Y(1) + 4 + k * 13, 1, line, !strcmp(line, "Third-party code:") ? 0x8fd0ff : 0xc0c8d0);
        }
    for (int r = menu_top; r < n && r < menu_top + MENU_ROWS; r++) {
        int i = menu_pages[page].item[r], y = MENU_ROW_Y(r - menu_top);
        if (i == sel) menu_fill(px + MENU_BAR_X, y - MENU_BAR_UP, pw - 2 * MENU_BAR_X, MENU_BAR_H, 0x2a5db0);
        u32 col = i == sel ? 0xffffff : 0xc0c8d0;
        menu_text(px + 24, y, 2, menu_name(i), col);
        if (MI_IS_CTL(i)) {   /* two columns, each right-aligned: the first key, and the gamepad control */
            int bit = menu_ctl[i - MI_CTL0].bit; char k[16];
            snprintf(k, sizeof k, "%.9s%s", !menu_key_opt(bit) ? "-" : keymap[bit][0] ? key_label(keymap[bit][0]) : "none",
                     keymap[bit][0] && keymap[bit][1] ? "+" : "");
            u32 vc = i == sel ? 0xffffff : 0x8fd0ff;
            menu_text(px + pw - 24 - 9 * 16 - (int)strlen(k) * 16, y, 2, k, vc);   /* the pad column fits "Triangle" */
            menu_text(px + pw - 24 - (int)strlen(pad_label(padmap[bit])) * 16, y, 2, pad_label(padmap[bit]), vc);
            continue;
        }
        const char *v = menu_value(i, 0);
        if (*v) {
            char buf[40]; snprintf(buf, sizeof buf, i == sel ? "< %s >" : "%s", v);
            menu_text(px + pw - 24 - (int)strlen(buf) * 16, y, 2, buf, i == sel ? 0xffffff : 0x8fd0ff);
        }
    }
    /* at most 56 characters fit in a line of this size */
    menu_text(px + 24, py + ph - 58, 1, "Up / Down or the mouse: choose    Left / Right: change", 0x9aa4b0);
    menu_text(px + 24, py + ph - 44, 1, "Cross or Enter: select   Triangle or the menu key: back", 0x9aa4b0);
    if (menu_note[0]) menu_text(px + 24, py + ph - 24, 1, menu_note, 0x8fd0ff);
    else if (sel == MI_CARD && menu_ncards) {   /* which file and when it was saved */
        char t[64], when[24] = "?"; time_t w = (time_t)menu_cards[menu_card_at].when; struct tm *tm = w ? localtime(&w) : NULL;
        if (tm) strftime(when, sizeof when, "%d %b %Y %H:%M", tm);
        const char *p = host_card_path(menu_cards[menu_card_at].slot), *q;   /* the name only: a --data folder can be long */
        if ((q = strrchr(p, '/'))) p = q + 1;
        if ((q = strrchr(p, '\\'))) p = q + 1;
        snprintf(t, sizeof t, "%.24s.bak%d, saved %s", p, menu_cards[menu_card_at].k, when);
        menu_text(px + 24, py + ph - 24, 1, t, 0x8fd0ff);
    }
    else if (MI_IS_CTL(sel)) {   /* all its keys and its gamepad control (at most 56 characters) */
        int bit = menu_ctl[sel - MI_CTL0].bit; char k[64], t[96];
        if (menu_key_opt(bit)) {   /* when all the keys need the room, the Cross hint and then the pad (the row shows it) give way */
            menu_keys_text(bit, k, sizeof k); snprintf(t, sizeof t, "Keys %s, pad %s. Cross: new key", k, pad_label(padmap[bit]));
            if (strlen(t) > 56) snprintf(t, sizeof t, "Keys %s, pad %s", k, pad_label(padmap[bit]));
            if (strlen(t) > 56) snprintf(t, sizeof t, "Keys %.51s", k);   /* 4 keys of 9 letters: 42 */
        }
        else snprintf(t, sizeof t, "No key setting; pad %s. Left / Right: change", pad_label(padmap[bit]));
        menu_text(px + 24, py + ph - 24, 1, t, 0x8fd0ff);
    }
    else menu_text(px + 24, py + ph - 24, 1, "Changes are saved. More settings are in the launcher.", 0x6f7a88);
}
/* where the menu picture is in the window: w x h, centred (every backend places it so) */
static int menu_place(int *cw, int *ch, int *w, int *h) {
    plat_client_size(cw, ch);
    if (*cw <= 0 || *ch <= 0) return 0;
    *w = *cw; *h = *ch;
    if (!g_aspect) { *h = *cw * 3 / 4; if (*h > *ch) { *h = *ch; *w = *ch * 4 / 3; } }
    return *w > 0 && *h > 0;   /* a window a pixel or two wide has no room for a 4:3 picture */
}
/* the entry (an MI_ number) under the pointer on that page, -1 for none; a row is its highlight bar in menu_draw */
/* the entry under the pointer, or -1; *pmx, *pmy get the pointer position the answer was worked out from (-1 when none) */
static int menu_row_at_pointer(int page, int *pmx, int *pmy) {
    int mx, my, cw, ch, w, h;
    *pmx = *pmy = -1;
    if (!plat_mouse_pos(&mx, &my)) return -1;
    *pmx = mx; *pmy = my;
    if (!menu_place(&cw, &ch, &w, &h)) return -1;
    /* OpenGL and Vulkan put (ch - h) / 2 rows below the picture, so with an odd number of bar rows the extra one is above
       it; the plain window puts (ch - h) / 2 rows above it */
    int top_bar = gfx->hw ? ch - h - (ch - h) / 2 : (ch - h) / 2;
    int x = (int)((long long)(mx - (cw - w) / 2) * MENU_W / w), y = (int)((long long)(my - top_bar) * MENU_H / h);
    const int top = MENU_ROW_Y(0) - MENU_BAR_UP;   /* the first highlight bar's top */
    if (x < MENU_PX + MENU_BAR_X || x >= MENU_PX + MENU_PW - MENU_BAR_X || y < top) return -1;
    int i = (y - top) / MENU_ROW_STEP;   /* a row on screen; menu_top rows are scrolled away above it */
    if (i >= MENU_ROWS) return -1;
    i += menu_top;
    return i < menu_pages[page].n && (y - top) % MENU_ROW_STEP < MENU_BAR_H ? menu_pages[page].item[i] : -1;
}
static void menu_show(void) {
    int cw, ch, w, h;
    if (!menu_place(&cw, &ch, &w, &h)) return;
    GfxFrame f; memset(&f, 0, sizeof f);
    f.fb = menu_px; f.fb_w = MENU_W; f.fb_h = MENU_H;
    f.cw = cw; f.ch = ch; f.w = w; f.h = h;
    f.filter = 1; f.fsr_sharp = g_fsr_sharp;   /* blended, never FSR: the text is small */
    f.vsync = g_vsync;   /* as the game's frames: opening the menu must not switch it (nor rebuild a Vulkan swapchain) */
    gfx->present(&f);
}

/* ---- input: the pad buttons as the game would get them, plus keys that always work here ---- */
enum { MB_UP = 1 << 4, MB_RIGHT = 1 << 5, MB_DOWN = 1 << 6, MB_LEFT = 1 << 7, MB_START = 1 << 3, MB_SELECT = 1 << 0,
       MB_CROSS = 1 << 14, MB_TRIANGLE = 1 << 12, MB_MENU = 1 << 16,
       MB_HELD = 1 << 17 };   /* one of pad_menu's controls is down: no action, but the wait after the menu must see it */
static int menu_pad_combo;   /* pad_menu is held on player 1's gamepad */
/* Win32 reads the keypad's Enter as the main one, so "numenter" is Enter there and is filtered like it; SDL tells them
   apart, so there numenter keeps its binding in the menu (-1 matches no key) */
#if defined(_WIN32) && !defined(DM_SDL)   /* the test plat_win32.c uses */
#define MENU_NUMENTER HK_NUMENTER
#else
#define MENU_NUMENTER (-1)
#endif
/* a and k are the same key on this front end: on Win32 Enter and numenter are one (MENU_NUMENTER) */
static int menu_same_key(int a, int k) {
    if (a == k) return 1;
    return MENU_NUMENTER > 0 && ((a == HK_ENTER && k == MENU_NUMENTER) || (a == MENU_NUMENTER && k == HK_ENTER));
}
static u32 menu_buttons(void) {
    static unsigned probe;
    u16 b = 0; u32 r;
    /* The arrows and Enter mean only their own menu action here (below), whatever the game's controls bind them to:
       an arrow bound to Cross would otherwise both move and select with one press, and the selection may be Exit. */
    for (int i = 0; i < 16; i++) for (int j = 0; j < MAXKEYS && keymap[i][j]; j++) {
        int k = keymap[i][j];
        if (k == HK_UP || k == HK_DOWN || k == HK_LEFT || k == HK_RIGHT || k == HK_ENTER || k == MENU_NUMENTER) continue;
        if (key(k)) { b |= (u16)(1 << i); break; }
    }
    mouse_input(&b);
    HostPad s;
    menu_pad_combo = 0; int menu_pad_one = 0;
    if (!test_nopad && !pads_away() && (pad_found[0] || probe++ % 60 == 0) && (pad_found[0] = plat_pad(0, &s)) != 0) {
        /* The controls that open the menu (pad_menu) mean only that in here, alone or together: with back+start, Start
           would otherwise select the highlighted entry on the way to closing the menu, and that entry may be Exit. */
        for (int i = 0; i < 16; i++)
            if (padmap[i] != X_NONE && padmap[i] != pad_menu[0] && padmap[i] != pad_menu[1] && xsrc(&s, padmap[i])) b |= (u16)(1 << i);
        if (s.ly > 16000) b |= MB_UP;
        if (s.ly < -16000) b |= MB_DOWN;
        if (s.lx < -16000) b |= MB_LEFT;
        if (s.lx > 16000) b |= MB_RIGHT;
        menu_pad_combo = pad_menu_held(&s) && plat_focused();
        /* those controls are not in b (above), so one of a pair held alone would be invisible: after a close with
           back+start, Back let go first, the wait for "nothing held" would end with Start down, and the game would get it */
        menu_pad_one = (pad_menu[0] && xsrc(&s, pad_menu[0])) || (pad_menu[1] && xsrc(&s, pad_menu[1]));
    }
    r = b;
    if (mouse_held) r |= MB_HELD;   /* a click that closed the menu must be let go before the game runs again */
    if (key(HK_UP)) r |= MB_UP;
    if (key(HK_DOWN)) r |= MB_DOWN;
    if (key(HK_LEFT)) r |= MB_LEFT;
    if (key(HK_RIGHT)) r |= MB_RIGHT;
    if (key(HK_ENTER)) r |= MB_CROSS;
    if (key(key_menu) || key(HK_ESCAPE) || menu_pad_combo) r |= MB_MENU;
    if (menu_pad_one) r |= MB_HELD;
    return r;
}
/* The four directions from the keyboard alone (the arrows and the keys mapped to them), not the menu key */
static u32 menu_arrow_keys(void) {
    static const int hk[4] = { HK_UP, HK_RIGHT, HK_DOWN, HK_LEFT };   /* pad bits 4 to 7: MB_UP MB_RIGHT MB_DOWN MB_LEFT */
    u32 r = 0;
    for (int i = 4; i < 8; i++) {
        int on = hk[i - 4] != key_menu && key(hk[i - 4]);   /* key_menu may be an arrow (key_parse) */
        for (int j = 0; !on && j < MAXKEYS && keymap[i][j]; j++) {
            int k = keymap[i][j];   /* the arrows mean only their own direction here, as in menu_buttons */
            on = k != key_menu && k != HK_ESCAPE && k != HK_UP && k != HK_DOWN && k != HK_LEFT && k != HK_RIGHT && k != HK_ENTER && k != MENU_NUMENTER && key(k);
        }
        if (on) r |= 1u << i;
    }
    return r;
}

/* --menu-at FRAME:KEYS (a test aid): the menu opens at that frame and gets these presses, one a turn: u d l r, x (select),
   t (back) and m (the menu controls). After the last one menu_<frame>.png is written and the menu closes, unless a press already closed it. */
static unsigned menu_test_frame; static const char *menu_test_keys;
void host_set_menu_test(const char *t) {
    menu_test_frame = (unsigned)strtoul(t, (char **)&t, 10);
    menu_test_keys = *t == ':' ? t + 1 : "";
}

/* Controls: wait for the key that a console button gets. -> the key, 0 to leave it as it is (Escape, the menu key, or
   nothing in 10 s), -1 for no key (Delete). In a --menu-at test the next character of the presses is the key: a capital
   letter or a digit, '-' for Delete, anything else leaves it. */
static int menu_wait_key(int page, int sel, const char **test) {
    if (test) {
        char c = **test ? *(*test)++ : 0;
        return (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ? c : c == '-' ? -1 : 0;
    }
    static unsigned char was[HK_COUNT];   /* what was down already: the key that chose the row is not the answer */
    for (int k = '0'; k < HK_COUNT; k++) was[k] = (unsigned char)key(k);
    for (int n = 0; n < 600; n++) {
        plat_pump();
        for (int k = '0'; k < HK_COUNT; k++) {
            if (k > '9' && k < 'A') continue;
            if (k > 'Z' && k < 256) continue;
            int d = key(k);
            if (d && !was[k]) return k == HK_ESCAPE || menu_same_key(k, key_menu) ? 0 : k == HK_DELETE ? -1 : k;
            was[k] = (unsigned char)d;
        }
        menu_draw(page, sel); menu_show(); plat_sleep_ms(16);
    }
    return 0;
}
/* give console button `bit` key k (or none, k = -1); a note says what happened */
static void menu_set_key(int bit, int k, const char *label) {
    if (!k) { snprintf(menu_note, sizeof menu_note, "%s: not changed.", label); return; }
    if (k > 0) {   /* keys the game keeps for itself */
        static const char *const hot[HOT_COUNT] = { "fullscreen", "resolution", "filter", "aspect", "FSR", "widescreen", "screenshot" };
        for (int i = 0; i < HOT_COUNT; i++) if (menu_same_key(hotkeys[i], k)) {
            snprintf(menu_note, sizeof menu_note, "%s is the %s key: not changed.", key_label(k), hot[i]); return;
        }
        if (menu_same_key(key_turbo, k)) { snprintf(menu_note, sizeof menu_note, "%s is the fast-forward key: not changed.", key_label(k)); return; }
    }
    const char *from = NULL;
    if (k > 0)   /* one key, one button: it leaves the button that had it */
        for (int b = 0; b < 16; b++) {
            if (b == bit) continue;
            int had = 0, o = 0;
            for (int j = 0; j < MAXKEYS; j++) { if (keymap[b][j] && menu_same_key(keymap[b][j], k)) had = 1; else keymap[b][o++] = keymap[b][j]; }
            while (o < MAXKEYS) keymap[b][o++] = 0;
            if (had) {
                menu_store_keys(b);
                for (int c = 0; c < 16; c++) if (menu_ctl[c].bit == b) from = menu_ctl[c].label;
            }
        }
    memset(keymap[bit], 0, sizeof keymap[bit]);
    if (k > 0) keymap[bit][0] = k;
    menu_store_keys(bit);
    if (k < 0) snprintf(menu_note, sizeof menu_note, "%s: no key now.", label);
    else if (from) snprintf(menu_note, sizeof menu_note, "%s: key %s (taken from %s).", label, key_label(k), from);
    else snprintf(menu_note, sizeof menu_note, "%s: key %s.", label, key_label(k));
}
/* step console button `bit` to the next or previous gamepad control; a button that had that control gets this one's */
static void menu_step_pad(int bit, int dir, const char *label) {
    int nx = (int)(sizeof xnames / sizeof *xnames), old = padmap[bit], c = (old + dir + nx) % nx;
    padmap[bit] = c; menu_store_pad(bit);
    const char *swap = NULL;
    if (c != X_NONE)
        for (int b = 0; b < 16; b++)
            if (b != bit && padmap[b] == c) {
                padmap[b] = old; menu_store_pad(b);
                for (int k = 0; k < 16; k++) if (menu_ctl[k].bit == b) swap = menu_ctl[k].label;
            }
    if (swap) snprintf(menu_note, sizeof menu_note, "%s: pad %s; %s gets %s.", label, pad_label(c), swap, pad_label(old));
    else menu_note[0] = 0;
}

static void menu_run(unsigned frame, const char *test) {
    if (!menu_bg) { menu_bg = malloc((size_t)MENU_W * MENU_H * 4); menu_px = malloc((size_t)MENU_W * MENU_H * 4); }
    if (!menu_bg || !menu_px) return;
    host_pad_rumble(0, 0, 0); host_pad_rumble(1, 0, 0);
    menu_capture = 1; present(); menu_capture = 0;   /* fb now holds the game's picture, also when the graphics card drew it */
    for (int y = 0; y < MENU_H; y++) for (int x = 0; x < MENU_W; x++)
        menu_bg[y * MENU_W + x] = (fb[(y * fb_h / MENU_H) * fb_w + x * fb_w / MENU_W] >> 2) & 0x3f3f3fu;
    int sel = MI_RESUME, page = 0, quit = 0;
    MenuSet opened; menu_get(&opened);   /* what Undo changes goes back to */
    static MenuCtl opened_ctl; menu_ctl_get(&opened_ctl);
    menu_note[0] = 0; menu_top = 0;
    if (unplug_note[0]) { snprintf(menu_note, sizeof menu_note, "%s", unplug_note); unplug_note[0] = 0; }   /* why it opened */
    menu_cards_scan();
    mouse_clicks_own = 1;
    if (!test) plat_menu_cursor(1);
    u32 prev = test ? 0 : menu_buttons();   /* what is held now does not count as a press */
    /* ...but a direction tapped in the same frame as the menu key, down and up already, is a press: the menu's first
       plat_pump forgets it (plat_key), so it counts in the first turn. Escape and Down at once: Down was lost. */
    u32 early = 0;
    if (!test && g_tap_hold) { early = menu_arrow_keys(); g_tap_hold = 0; early &= ~menu_arrow_keys(); g_tap_hold = 1; }
    /* a pointer resting on a row does not take the choice: only one that moved since the last turn does. -2: a scripted
       run's first turn counts as a move, as before */
    int prev_mouse = mouse_held, last_mx = -2, last_my = -2, last_row = -1;
    if (!test) last_row = menu_row_at_pointer(page, &last_mx, &last_my);
    int last_cw = 0, last_ch = 0, last_aspect = g_aspect;
    if (!test) plat_client_size(&last_cw, &last_ch);
    for (;;) {
        u32 hit;
        if (test) {
            char c = *test ? *test++ : 0;
            hit = c == 'u' ? MB_UP : c == 'd' ? MB_DOWN : c == 'l' ? MB_LEFT : c == 'r' ? MB_RIGHT : c == 'x' ? MB_CROSS : c == 't' ? MB_TRIANGLE
                : c == 'm' ? MB_MENU | MB_START | MB_SELECT : 0;   /* m: the menu controls, with the meanings they must not have here */
            if (!c) {
                menu_draw(page, sel); menu_show();
                char name[64]; snprintf(name, sizeof name, "menu_%05u.png", frame);
                u32 *keep = fb; int kw = fb_w, kh = fb_h, ks = g_shot_window;
                fb = menu_px; fb_w = MENU_W; fb_h = MENU_H; g_shot_window = 0;
                save_png(name);
                fb = keep; fb_w = kw; fb_h = kh; g_shot_window = ks;
                break;
            }
        } else {
            plat_pump();
            u32 b = menu_buttons();
            hit = (b & ~prev) | early; prev = b; early = 0;
            /* the mouse: moving onto an entry chooses it; a left click works it like Cross, a right click on an entry
               with a value steps back one value, and a right click anywhere else is Back */
            /* a click counts once: as a button that is down now and was not last turn, or as one that went down and
               came up again inside this turn (a fast click, a touchpad tap), which mouse_held never sees */
            int mx, my, row = menu_row_at_pointer(page, &mx, &my), clicks =(mouse_held & ~prev_mouse) | (test_nopad ? 0 : plat_mouse_pressed());   /* nopad: as mouse_input */
            prev_mouse = mouse_held;
            /* The picture moving under a pointer that stays put is not a choice: a change of Fullscreen or Aspect
               resizes or re-centres it, and the window may take a few turns to get its new size. */
            int cw, ch; plat_client_size(&cw, &ch);
            /* nor is a list scrolling under it (Down on the Controls page): only a pointer that moved chooses, from the
               same reading the row came from */
            /* and only onto another row: a nudge inside the row it rests on (Exit, say) must not undo a keyboard choice.
               After a scroll the row under it is another one even where the pointer has not left its screen line */
            int moved = mx >= 0 && (mx != last_mx || my != last_my);
            if (cw == last_cw && ch == last_ch && g_aspect == last_aspect && row >= 0 && moved && row != last_row) sel = row;
            /* the row the pointer last moved over: a scroll under it does not change that, a resize of the picture does
               (the row it rests on then is the one it is over) */
            if (moved || cw != last_cw || ch != last_ch || g_aspect != last_aspect) last_row = row;
            last_mx = mx; last_my = my; last_cw = cw; last_ch = ch; last_aspect = g_aspect;
            if ((clicks & 1) && row >= 0) { sel = row; hit |= MB_CROSS; }
            if (clicks & 2) {
                if (row >= 0 && (menu_ini[row] || MI_IS_CTL(row))) { sel = row; hit |= MB_LEFT; }
                else hit |= MB_TRIANGLE;
            }
        }
        if (hit & MB_MENU) break;   /* before anything else: the press that closes the menu selects nothing */
        if (hit & (MB_UP | MB_DOWN)) {   /* within the page, round at the ends */
            int n = menu_pages[page].n, r = 0;
            while (r < n && menu_pages[page].item[r] != sel) r++;
            if (hit & MB_UP) r = (r + n - 1) % n;
            if (hit & MB_DOWN) r = (r + 1) % n;
            sel = menu_pages[page].item[r % n];
        }
        /* to another page and back: Triangle (or Select) on a later page is Back, not close */
        int turn = -1, back = 0;
        if ((hit & (MB_CROSS | MB_START)) && sel == MI_MORE) turn = 1;
        if ((hit & (MB_CROSS | MB_START)) && sel == MI_CONTROLS) turn = 2;
        if ((hit & (MB_CROSS | MB_START)) && sel == MI_ABOUT) turn = MENU_ABOUT_PAGE;
        if (page > 0 && ((hit & (MB_TRIANGLE | MB_SELECT)) || ((hit & (MB_CROSS | MB_START)) && sel == MI_BACK))) { turn = menu_pages[page].up; back = 1; }
        if (turn >= 0) {
            sel = back ? menu_pages[page].from : menu_pages[turn].item[0];
            page = turn; menu_top = 0;
            menu_note[0] = 0; menu_card_armed = 0;
            if (!test) last_row = menu_row_at_pointer(page, &last_mx, &last_my);   /* the pointer resting where it was does not choose on the new page */
            if (!test) { menu_draw(page, sel); menu_show(); plat_sleep_ms(16); }
            continue;
        }
        int dir = (hit & MB_RIGHT) ? 1 : (hit & MB_LEFT) ? -1 : 0;
        if (menu_card_armed && (sel != MI_CARD || dir)) { menu_card_armed = 0; menu_note[0] = 0; }   /* the question is off */
        if (sel == MI_CARD && dir && menu_ncards) { menu_card_at = (menu_card_at + dir + menu_ncards) % menu_ncards; menu_note[0] = 0; }
        if (sel == MI_CARD && (hit & (MB_CROSS | MB_START))) {
            int s = menu_cards[menu_card_at].slot, k = menu_cards[menu_card_at].k;
            if (!menu_ncards) snprintf(menu_note, sizeof menu_note, "No backups yet: one is made when the game saves.");
            else if (!menu_card_armed || (!test && plat_now_ms() - menu_card_armed_at < 1000)) {   /* at most 56 characters (menu_draw) */
                /* a confirm within 1 s of the question only asks again: the second click of a double click (Windows
                   allows up to 900 ms between them) must not restore the card and close the game */
                menu_card_armed = 1; menu_card_armed_at = plat_now_ms();
                snprintf(menu_note, sizeof menu_note, "Cross again: card %d gets backup #%d, the game closes.", s + 1, k);
            } else if (host_card_restore(s, k)) { quit = 1; break; }   /* the next start loads it */
            else {   /* a failed restore may have moved the backups down part way: the list is read again, so a retry
                        picks the backup it shows (the chosen one is kept as .restoringN beside the card, see the log) */
                menu_cards_scan();
                snprintf(menu_note, sizeof menu_note, "Not restored: the log says why.");
            }
            if (test) fprintf(stderr, "[menu] %s\n", menu_note);
            hit &= ~(MB_CROSS | MB_START);
        }
        if (MI_IS_CTL(sel)) {   /* a console button: Left / Right its gamepad control, Cross a new key */
            int bit = menu_ctl[sel - MI_CTL0].bit; const char *label = menu_ctl[sel - MI_CTL0].label;
            if (dir) menu_step_pad(bit, dir, label);
            if (hit & (MB_CROSS | MB_START)) {
                if (!menu_key_opt(bit)) snprintf(menu_note, sizeof menu_note, "%s has no key setting, only a gamepad control.", label);
                else {
                    snprintf(menu_note, sizeof menu_note, "Press a key for %s. Delete: none. Escape: keep.", label);
                    if (!test) { menu_draw(page, sel); menu_show(); }
                    menu_set_key(bit, menu_wait_key(page, sel, test ? &test : NULL), label);
                    if (!test) prev = menu_buttons();   /* the key just pressed is not a menu press */
                }
            }
            if (test && (dir || (hit & (MB_CROSS | MB_START))) && menu_note[0]) fprintf(stderr, "[menu] %s\n", menu_note);
            hit &= ~(MB_CROSS | MB_START); dir = 0;
        }
        if (hit & (MB_CROSS | MB_START)) {
            if (sel == MI_CTL_DEF) {
                int n = menu_ctl_put((const int (*)[MAXKEYS])keymap_def, padmap_def);
                if (n) snprintf(menu_note, sizeof menu_note, "%d button%s back to the default controls.", n, n == 1 ? "" : "s");
                else snprintf(menu_note, sizeof menu_note, "The controls are the defaults already.");
                if (test) fprintf(stderr, "[menu] %s\n", menu_note);
            }
            if (sel == MI_RESUME) break;
            if (sel == MI_EXIT) { quit = 1; break; }
            if (sel == MI_LOGS) {   /* in fullscreen the folder opens behind the game; the menu stays open either way */
                if (!test && !crash_open_folder()) fprintf(stderr, "[menu] could not open the game folder\n");
                if (test) fprintf(stderr, "[menu] Open log folder (not opened in a test)\n");
            }
            if (sel == MI_COPYLOG) {   /* at most 56 characters (menu_draw) */
                size_t bytes = 0; int r = test ? 0 : menu_copy_log(&bytes);   /* a test leaves the clipboard alone */
                if (r == 1) snprintf(menu_note, sizeof menu_note, "Log copied (%u KB): paste it with Ctrl+V.", (unsigned)((bytes + 1023) / 1024));
                else snprintf(menu_note, sizeof menu_note, "%s", test ? "Copy log (not copied in a test)." : r == 0 ? "No log of this run: start it from the launcher." :
                              r == -1 ? "The log is empty." : "Could not copy the log.");
                fprintf(stderr, "[menu] %s\n", menu_note);
            }
            if (sel == MI_REVERT || sel == MI_RESET) {
                int n = menu_put(sel == MI_REVERT ? &opened : &menu_defaults);
                if (sel == MI_REVERT) n += menu_ctl_put((const int (*)[MAXKEYS])opened_ctl.keys, opened_ctl.pad);   /* Undo covers the controls too */
                /* at most 56 characters (menu_draw) */
                const char *pl = n == 1 ? "" : "s";
                if (!n) snprintf(menu_note, sizeof menu_note, sel == MI_REVERT ? "Nothing to undo." : "These settings are at their defaults.");
                else if (sel == MI_REVERT) snprintf(menu_note, sizeof menu_note, "%d setting%s set back to when the menu opened.", n, pl);
                else snprintf(menu_note, sizeof menu_note, "%d setting%s reset. Undo changes brings them back.", n, pl);
                if (test) fprintf(stderr, "[menu] %s\n", menu_note);
                if (!test) last_row = menu_row_at_pointer(page, &last_mx, &last_my);   /* Fullscreen may have moved the window */
            }
            dir = 1;
        }
        if (dir && menu_ini[sel]) {
            menu_note[0] = 0;
            menu_change(sel, dir); config_store(menu_ini[sel], menu_value(sel, 1));   /* saved at once */
            if (!test) last_row = menu_row_at_pointer(page, &last_mx, &last_my);   /* the change may have moved the window (above) */
        }
        if (page == 0 && (hit & (MB_TRIANGLE | MB_SELECT))) break;
        if (!test) { menu_draw(page, sel); menu_show(); plat_sleep_ms(16); }
    }
    if (quit) host_quit();
    /* the button that closed the menu must not reach the game: wait until nothing is held (2 seconds at most) */
    for (int n = 0; !test && n < 120 && menu_buttons(); n++) { plat_pump(); plat_sleep_ms(16); }
    mouse_clicks_own = 0;
    if (!test) plat_menu_cursor(0);
}
