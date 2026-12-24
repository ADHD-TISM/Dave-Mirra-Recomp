# dmrecomp

<a href="https://recomplauncher.com"><picture><source media="(prefers-color-scheme: dark)" srcset="https://recomplauncher.com/assets/press/launcher/badge-light.svg"><img alt="Get it on RecompLauncher" src="https://recomplauncher.com/assets/press/launcher/badge-dark.svg" height="48"></picture></a>

Static recompilation of Dave Mirra Freestyle BMX (PS1, NTSC-U, SLUS-01026) and Dave Mirra Freestyle BMX: Maximum Remix
(SLUS-01347) for Windows.

The game's MIPS code is translated to C ahead of time and linked against a small
runtime that stands in for the PS1 hardware. No game code or assets are stored
here: `gen/` is produced from your own disc image, and the game reads everything
else from that image when it runs. The repository does carry a few game-specific
numbers: the addresses of functions in the game's executable that static
analysis cannot find (`games/*/extra_*.txt`) and some constants in the tools and
runtime. You need your own copy of the game; this project is not affiliated
with its publisher or developer, and Dave Mirra Freestyle BMX is their trademark.
No BIOS file is needed.

Released under the MIT license (see `LICENSE`), except `third_party/rl_achievements`, which keeps its own license (see
`SOURCE.txt` there).

## How to play

1. You need your own disc image of the USA release: Dave Mirra Freestyle BMX (SLUS-01026, the original release; the
   Greatest Hits release has not been tried) or Maximum Remix (SLUS-01347), as a .cue with its .bin tracks, or a .chd.
2. In RecompLauncher: find the game, pick your disc image on its page, and press Play. The first time, it builds the
   game from your disc (a few minutes; on Windows it downloads a C compiler and SDL2 for gamepads, about 200 MB). Do
   not skip the setup: the Windows release has no program of its own to start without it.
3. Without RecompLauncher on Windows: from v1.2.12 the Windows zip holds no program with a window, only the launcher
   file and the official Python that RecompLauncher runs it with (signed by the Python Software Foundation, which virus
   scanners trust far more than the program it replaces). Install Python 3 from
   [python.org](https://www.python.org/downloads/) (with Tk, as its installer does by default), then run
   `dmlauncher.py` from the zip's folder (double-click it, or `py dmlauncher.py`). Pick your disc image; the first
   time, press Download on the Update tab, then Build; after that, Play. Releases up to v1.2.11 had a program,
   `Dave Mirra Freestyle BMX.exe`, that does the same. Updating such an install by hand: delete its old program and
   `_internal` folder, then move the new zip's folder contents into it. Your `tools`, `project`, `work`, `game` (saves
   and settings), `launcher.json` and `Dave Mirra BMX` folder stay.
4. Without RecompLauncher on Linux: download the `.AppImage` or the `.tar.xz` from the
   [releases page](https://github.com/ADHD-TISM/Dave-Mirra-Recomp/releases) and start the program in it. Since v1.2.10
   the `.tar.xz` holds one folder, `Dave Mirra Freestyle BMX`. Updating an install from v1.2.9 or older by hand: unpack
   the new one somewhere else, then move the new folder's contents into your old folder, replacing the old program.
   Your `tools`, `project`, `work`, `game` (saves and settings), `launcher.json` and `Dave Mirra BMX` folder stay.

## Games

Each supported game has a profile in `games/<id>.json` (its executable, overlays, overlay load address, the one
function the CPU assist must not speed up) and its entry-point lists in `games/<id>/extra_*.txt`. `tools/regen.py`
translates the game whose executable is on the disc and writes `gen/game.h`, which tells the runtime which game
it was built for. `dmbmx` is Dave Mirra Freestyle BMX, `maxremix` is Maximum Remix. The launcher builds each into its
own folder (`game/<id>/`, with its own settings and saves) and picks the game from the disc image.

## Build

Needs Python 3, CMake, MinGW-w64 gcc, and Git Bash (or MSYS2) for the `sh` scripts.

```
python tools/extract_iso.py "<your image>.bin" ../disc
sh tools/regen.sh ../disc        # add a game id (dmbmx, maxremix) to force one
cmake -S . -B build -G "MinGW Makefiles"
cmake --build build -j
```

**Linux / Steam Deck (early work in progress, expect rough edges):** the game has an SDL2 front end (`runtime/plat_sdl.c`). It needs gcc, CMake,
SDL2 and OpenGL development files (Debian/Ubuntu: `build-essential cmake libsdl2-dev libgl-dev`), then the same two
`cmake` lines without `-G`. Tested on Ubuntu 22.04 under WSL: scripted runs give the same picture and sound as the
Windows build, at 1x and 2x, with and without OpenGL. Not yet tried: real Linux hardware or a Steam Deck, and sound
output and gamepads there. `cmake -DDM_SDL=ON` builds this front end on Windows too (with SDL2's MinGW package on
`CMAKE_PREFIX_PATH`).

**Steam Deck (untested, written from documentation):** SteamOS has no compiler and a read-only system, so the launcher
downloads a portable one (Zig, about 55 MB, version and checksum pinned) and SDL2's header files into `tools/`, and
links against the SDL2 and OpenGL libraries the Deck already has. Run `python3 dmlauncher.py` in Desktop Mode
(Konsole), build, then use "Add to the applications menu (for Steam)" (or `python3 dmlauncher.py shortcut`) and in
Steam choose Games > Add a Non-Steam Game to My Library. In Game Mode the game starts fullscreen and the Deck's
controls arrive as a normal gamepad through Steam Input. The download-and-build step has been run under WSL with no
compiler on the path, and the game it builds matches the Windows build's pictures and sound. Gamepad handling is checked
with `tools/padtest.c` (virtual controllers). Not verified on a Deck: anything else, including Game Mode, real controllers
and rumble, the launcher window on SteamOS, and sound out of the Deck.

## Run

```
build/dmrecomp.exe "<your image>.cue"
```

Without a disc on the command line, the game looks in the working directory (the game's folder when it is started by
double-click; the launcher always passes the disc it was given). It tries `game.cue`, `game.bin` and the game's own name with its serial first. Otherwise
it takes a .cue whose name has the serial in it (SLUS-01026, or SLUS-01347 for Maximum Remix; in any case), then the only
.cue there, then, if there is no .cue at all, the only .bin.

Keys: arrows = d-pad, Z = Cross, X = Circle, A = Square, S = Triangle,
Q/W = L1/R1, 1/3 = L2/R2, Enter = Start, Backspace = Select, Tab = fast-forward.
Gamepads work too (see Controllers below for which); our own menus name their buttons as on a PlayStation pad (Cross, Circle, Select, L1), whatever pad is attached. The mouse works too: the wheel steps up and down (hold left Shift to step left and right), left click is Cross (accept), right click is Triangle (back) and middle click is Start.
Every key and mouse button can be changed (see Settings; the launcher has a "Press a key..." button for each).

Escape opens a menu while playing (on player 1's gamepad: hold Select and Start: Back and Start on an Xbox pad, Share and Options on a DualShock 4, Create and Options on a DualSense; `pad_menu` changes that). The game stands still while it is open. Its first
page changes the internal resolution, picture filter, aspect ratio, FSR, widescreen, fullscreen, volume and rumble, and
has More... and Exit game. More... opens a second page (Triangle or Back returns to the first): Undo changes sets those
settings back to what they were when the menu was opened; Reset to defaults gives them the values of a new settings file (Undo
changes brings them back while the menu is still open; both cover VSync too). VSync turns `vsync` (below) on or off at
once. Other settings in the file are not touched. Card backup restores
one of the card backups (below): Left / Right pick card 1 or 2 and backup #1 to #3 (the line under the menu names the
file and when it was saved), Cross asks, and Cross again (at least 1 second later; a quicker one, such as the second
click of a double click, only asks again) restores it and closes the game, because the game keeps the
card in memory and would save over it; the next start loads the restored card. The card it replaces becomes `.bak1`,
so a restore can be undone the same way. Controls opens a third page with each console button's first key and gamepad
control (the line under the menu lists all its keys). Cross on a button, then a key, gives it that key alone (Delete: no
key, Escape: keep); a key another button had leaves that button, and the display keys, fast-forward and the menu key
are refused. Left / Right step its gamepad control; a button that had the new control gets the old one. L3 and R3 have
only a gamepad control. Default controls puts back the built-in keys and controls, and Undo changes covers controls too.
More than one key per button is set in the launcher or the file. Open log folder shows
the game folder (logs, crash reports) in the file browser; in fullscreen it opens behind the game. Copy log puts the
end of this run's `last-run.log` (1 MB at most) on the clipboard, to paste into a bug report. About shows the version and
the licences of the code the game uses (the full list: `THIRD_PARTY_LICENSES.md`). What is
changed in the menu is written to `dmrecomp.ini`. The menu works with the mouse too: moving onto an entry chooses it, left click
selects it, and right click steps a setting back one value (anywhere else it goes back a page, or closes the menu). In the menu the mouse
buttons do only this; they go back to their game buttons once it is closed.

## Settings

The first run writes `dmrecomp.ini` in the working directory. Its defaults give
the original console picture; delete the file to get them back.

The file's `config_version` line says which layout it has (3 now; a file without the line, from v1.2.6 or before, is 1).
The game updates an older file at start: it first copies it to `dmrecomp.ini.v<old number>.bak` (kept if it is already
there; if no copy can be made, the file is left as it is), then
changes what the new layout needs and writes the new number. A file from a newer build is read as it is and never
rewritten by the update. A number setting in the file that is out of range (`scale`, `volume`, `fsr_sharpness`,
`window_size`, `fullscreen_size`, `stick_deadzone`) is used as the nearest value the game takes, stderr says so, and
that value is written into the file, so the warning comes once (not for a file from a newer build, whose range may be
wider). `--set` takes only valid values.

| Setting | Values | Key while playing |
| --- | --- | --- |
| `scale` | `1` original, `2`, `4`, `8` internal 3D resolution; `match` follows the window, also when its size changes. With `gpu_gl = 1` it draws the picture at exactly the size it has in the window, whatever that is (3840x2160 for a widescreen picture on a 4K screen, 2880x2160 for a 4:3 one), so nothing is stretched and the filters and FSR have nothing to do; the window title shows the size. After the window or the console's own picture size changes, the old picture is stretched for about a tenth of a second first. If the graphics card cannot make a picture that large, or with `gpu_gl = 0`, it picks the largest of 1, 2, 4 and 8 whose 240 lines fit the height of a 4:3 picture in the window (4x at 1080 or 1440 lines, 8x from 1920 lines), never wider than the graphics driver can show. With `gpu_gl = 0` the CPU draws it: 4 is 16 times the pixels and 8 is 64 times, so use 2 on a laptop | F6 cycles 1, 2, 4, 8, match |
| `scale_auto` | `1` drops `scale` by itself when the game cannot hold full speed, `0` never. After a drop from `match`, the lower scale stays for the rest of the run | |
| `gpu_gl` | `1` draws the picture above 1x on the graphics card instead of the CPU (under `renderer = gl` it needs an OpenGL 3.3 context, under `renderer = vulkan` a Vulkan device, under `renderer = auto` Vulkan's renderer if it can start on a device that does not itself draw on the CPU, and otherwise OpenGL's; for OpenGL that means shaders, framebuffers and a depth-stencil buffer; without 3.3 the whole OpenGL path is skipped and the platform stretches the picture, and other missing pieces fall back to the CPU picture). **Early prototype**, off by default: played by hand with both games on Windows on an AMD Radeon RX 7900 XTX, and a scripted run matches the CPU picture to under 0.9% of pixels on its worst frame; on Linux only under WSL 2: with Mesa's D3D12 OpenGL driver a scripted run gives the same pictures as on Windows, and under `renderer = vulkan` on Mesa's software driver (lavapipe) the same scenes with up to 0.15 % of a picture's pixels differing; on Windows, scripted runs only (not played by hand) on a laptop's GeForce GTX 1050 Ti and Intel UHD Graphics 630, with the code of commit `2abdd12` (the drawing code has changed since; `docs/renderer-roadmap.md`, phase 6); not tried on Linux with a graphics card's own driver or on a Steam Deck (how to test it: `docs/gpu-renderer-testing.md`) | `0` |
| `vertex_precision` | `1`: above 1x, the corners of 3D polygons are placed between whole pixels, at the eighth of a pixel the GTE worked out, so the scene wobbles less as it moves (PGXP-like, from a table of this frame's projections looked up by screen word; only in the 3D slots of the 3D scene's drawing list, so menus, the HUD and text never move; models the game draws in the HUD slots, such as those very near the camera, stay on whole pixels). `0`: whole pixels, as the console drew them. Nothing changes at 1x | `1` |
| `renderer` | `auto` (default) uses Vulkan when it can do everything asked and OpenGL otherwise, then the plain window: a Vulkan device that itself draws on the CPU (Mesa's lavapipe, for one) gives way to OpenGL, and so does, with `gpu_gl = 1`, one that cannot draw the picture on the card. `vulkan` tries Vulkan first too, but keeps it in both cases. `gl` shows the picture with OpenGL and never tries Vulkan: set it if the picture is wrong under Vulkan. The default was `gl` before: a `dmrecomp.ini` from a release up to v1.1.5 has no `renderer` line and so gets `auto` from now on; only a file written by a development build made after the setting was added says `renderer = gl` and keeps OpenGL until that line is changed. The game says on stderr which one it uses and why (`[video] renderer = ...`). **Early prototype**: Vulkan shows the picture with the filters and FSR, and with `gpu_gl = 1` it draws the above-1x picture on the graphics card too (a scripted run of each game gives the same pictures as the OpenGL one, and both games were played by hand); tried on an AMD Radeon RX 7900 XTX, in scripted runs on Windows on a laptop's GeForce GTX 1050 Ti and Intel UHD Graphics 630 (the code of commit `2abdd12`, changed since), and on Linux under WSL 2 with Mesa's software Vulkan driver (lavapipe, which needs `renderer = vulkan`), only | |
| `filter` | `nearest` sharp pixels, `smooth` blended, `sharp-bilinear` sharp pixels of even size, blended only at their edges (OpenGL and Vulkan; the plain window shows it as `smooth`) | F7 |
| `aspect` | `4:3`, `stretch` | F8 |
| `integer_scale` | `0`, `1` whole multiples of 240 lines only | |
| `fullscreen` | `0`, `1` | F11 or Alt+Enter |
| `window_size` | `auto` (960x720) or `WxH` | |
| `fullscreen_size` | `native` or `WxH`: switches the display to that mode | |
| `monitor` | `auto` (where Windows puts the window, as before), `primary`, or a monitor's own name such as `Dell AW3418DW` (any part of it, case ignored; `Name#2` for the second of two with one name). Windows only; read at start, so a change in the menu's Monitor row counts from the next start. A monitor that is not connected gives the primary one. The log lists the names | |
| `widescreen` | `off`, `16:9`, `16:10`, `21:9`, `32:9` (experimental), or another shape up to 6:1 typed in | F10 cycles off, 16:9, 21:9, 32:9 |
| `upscale` | `off`, `fsr` AMD FidelityFX Super Resolution 1 | F9 |
| `vsync` | `0` (default) shows each frame as soon as it is ready, as before (Vulkan: its immediate mode when the driver has it, else the closest it has), so the picture can tear; `1` shows frames only at the monitor's refresh, so it never tears (Vulkan and OpenGL; not the plain window without either, and the log says when an OpenGL driver refuses). Under Vulkan, `1` uses the mailbox mode when the driver has it (the newest frame is shown at each refresh and nothing waits), else the wait-for-refresh mode (fifo), as OpenGL does with swap interval 1 (AMD's Windows Vulkan driver has no mailbox). With waiting, the game keeps the console's 59.94 Hz only on a screen of about 60 Hz or faster: below that it runs at the screen's rate (slower, and the sound gets gaps: it cannot be stretched that far), a screen near 60 Hz may repeat a frame now and then, and fast-forward is capped at 8 times the refresh rate. While `vsync` is on, `scale_auto` does not lower the resolution (a frame that waited would count as late). The game's log names the Vulkan mode in use (`[video] Vulkan present mode`) | in the menu (More...) |
| `fsr_sharpness` | `0`-`100`, how much sharpening FSR adds | |
| `antialias` | `off`, `fxaa`: FXAA (fast approximate anti-aliasing) smooths the stair steps on edges, in one pass at the internal picture's size before the filter or FSR enlarges it. OpenGL and Vulkan; the plain window has none. It softens the HUD and text a little too | |
| `cpu_assist` | `1` hold 30 fps, `0` console timing | |
| `skip_intro` | `always` (default) skips the three movies shown when the game starts (about 2 minutes 20 seconds) every time, by pressing Start for you while they play; `after_first` plays them at the first start only, then sets `intro_seen = 1` (set it to `0` to see them again); `never` shows them. Files from before `config_version` 3 said `1` (now `always`) or `0` (now `never`), so nothing changes for them. It switches itself off 5 seconds after the last of them, so a movie watched later from the menus should play (by design; none was watched to check), and a run with `--auto-start` or a button script is left alone. Checked with both games on Windows by timed runs, not by hand and not on the Linux build | |
| `reverb` | `1` console echo effect, `0` dry | |
| `dualshock` | `1` DualShock (sticks, rumble), `0` plain digital pad | |
| `rumble` | `1`, `0` | |
| `stick_deadzone` | `0` to `50` (percent, default `0`, off): stick travel from the centre that reads as centred | |
| `tap_hold` | `1` (default) a key tap shorter than a frame still counts, and each key press reaches the game for 4 frames at least, with 4 frames let go before the next (the game reads its pad only every second or third frame); `0` the keys go to the game exactly as they are held, as before | |
| `volume` | `0` to `100` (percent) | in the menu while playing, in steps of 10 |
| `player2` | `1` a second gamepad is player 2, `0` off | |
| `log_level` | `normal`, or `verbose`: the log also gets every change of player 1's buttons and a timing line each second (about 1 MB an hour), for a bug report | |
| `key_up` ... `key_r2` | up to four keys each, separated by commas: letters, digits, `up down left right enter backspace tab space lshift rshift lctrl rctrl lalt ralt comma period slash semicolon minus equals lbracket rbracket backslash quote grave escape insert delete home end pageup pagedown capslock f1`..`f12 num0`..`num9 numadd numsub nummul numdiv numdot numenter none` | |
| `key_fast_forward` | one key | hold to fast-forward |
| `key_fullscreen`, `key_scale`, `key_filter`, `key_aspect`, `key_fsr`, `key_widescreen` | one key each | defaults F11, F6, F7, F8, F9, F10; Alt+Enter also toggles fullscreen |
| `key_screenshot` | one key | default F12: saves what the window shows (at the window's size with OpenGL or Vulkan; the internal picture in the plain window), without the menu, as `screenshots\<game>-<date>-<time>.png` in the folder the game runs in (the game folder; under RecompLauncher its data folder). It does nothing while the same key belongs to a button or another key setting |
| `key_menu` | one key | opens the menu while playing; default `escape` |
| `pad_menu` | one gamepad control, or two joined by `+` that are held together, or `none` | opens the menu from player 1's gamepad; default `back+start`. Examples: `ls+rs` (both sticks pressed), `lb+rb`, `back`. The press that opens the menu does not reach the game; of two controls, the game can get the one that is pressed a moment before the other |
| `mouse_left`, `mouse_right`, `mouse_middle`, `mouse_x1`, `mouse_x2`, `wheel_up`, `wheel_down` | the pad button each presses: `up right down left start select cross circle square triangle l1 r1 l2 r2 l3 r3 none` | defaults cross, triangle, start, none, none, up, down |
| `pad_up` ... `pad_r3` | a gamepad control: `a b x y lb rb lt rt start back ls rs up down left right none` (the file uses Xbox names; the menu and the launcher show them as Cross, Circle, Square, Triangle, L1, R1, L2, R2, Start, Select, L3, R3) | |

Command line: `--scale N`, `--fullscreen`, `--console-cpu`, and
`--set name=value` for any setting. Hotkey changes are not written back to the
file.

`widescreen` (experimental) squeezes the game's 3D projection horizontally and stretches the picture to the wider shape, so 3D keeps its
proportions and the sides show more of the scene. It applies only while 3D is being drawn; menus stay 4:3. The HUD and the texts drawn over a
3D scene (the timer, the score, the pause and finish menus) keep their shape too: they are squeezed by the same amount, towards the middle of
the picture, so at 16:9 they sit inside its middle three quarters (at 32:9, its middle three eighths). A flat item that spans the whole width (a fade) is stretched, so that it
covers the picture. What counts as flat is decided by where the game puts it in its drawing order (`hud_slot` in `games/<id>.json`, found
by measuring one level of each game), and a polygon there whose corners all came from the 3D projection is left alone. The game leaves out objects that are outside its own view before it draws; that view is widened to match, so objects at
the sides no longer appear and vanish. Anything the game leaves out by another rule (distance, for one) is unchanged.
The sky backdrop is made of rows of flat tiles that the game moves with the camera; it gets the same squeeze, and the game's sky routine is made
to draw as many more tiles at each side as the wider view needs (`sky_slot` and `patches` in `games/<id>.json`: four instructions of that
routine are replaced when the code is translated, each checked against what the disc holds). With widescreen off the routine draws exactly
what it always did.

The console cannot cut a polygon where it passes the camera: a corner very close to the camera, or behind it, is projected as if it were at
half the projection distance and pinned to the edge of its range, so a wall or fence beside the camera comes out misshapen or with a gap.
At 4:3 that happens outside the picture; a wider view brings it in. With widescreen on (`near_clip` and `vertex_y` in both profiles),
the GTE keeps where each projected corner is in front of the camera, the GPU step cuts a polygon with such a corner at a plane just in front
of the camera and projects its corners again exactly, and the facing test of such a triangle uses the corners' places instead of their
wrong screen positions (`runtime/near_clip.h`). The game's own rule that hides polygons wholly up against the camera (a bush or crate the
camera passes through) is kept. A cut polygon is split into smaller ones in 3D, so its texture bends far less (each piece is still drawn without
perspective correction, as on the console). Things right beside
the camera now show their true perspective: the console's projection pulled their near ends into the picture.

`upscale = fsr` runs the picture through FSR 1 (edge-directed upscaling plus sharpening, as two OpenGL shaders) when the window is 
larger than the game's internal picture; if the graphics driver lacks the needed OpenGL features it falls back to the plain picture. 
It only changes how the finished picture is enlarged, so it works at any internal `scale`. DirectX 12 and DLSS are not used: the game draws on the CPU, 
and DLSS needs motion and depth data that a software renderer does not have.

At `scale` 1 the picture is pixel-identical to the console-resolution renderer.
At 2 and 4, polygons are drawn a second time into a larger copy of video memory;
textures are still sampled at their original resolution, and sprites, lines and
movies are enlarged as blocks. Polygons and sprites are drawn by worker threads
at every scale, the console picture included: each thread owns its own rows, and
the drawing queue is drained before a polygon would read video memory that a
queued one writes (or the other way round), so the picture is the same as drawn
on one thread. The window is drawn with
OpenGL (GDI if that is unavailable).

Controllers are XInput gamepads: the first is player 1 (together with the
keyboard), the second is player 2. The game sees DualShock pads, detects them
and drives the motors itself. It never switches the pads to analog mode, so the
left stick acts as the d-pad.

PlayStation, Switch and other gamepads that XInput does not see work on Windows
when `SDL2.dll` (SDL 2.0.12 or later, 64-bit) is in the game's own folder; a copy
anywhere else is not used. The launcher downloads SDL's own 2.30.9 build from
github.com/libsdl-org/SDL (checksum pinned, about 0.6 MB) only during setup, when
you accept the downloads, and puts it beside the game after each build, with
`README-SDL.txt`, which SDL asks to go with it (zlib licence). A build never
downloads: without the downloaded copy it puts none there (a pinned copy already
beside the game stays), and the log says so. An `SDL2.dll` beside the game that is not that build is removed before the
game starts; if it cannot be removed, the game is not started. The log then says `[pad] SDL2 loaded`, and `[pad] found
...` for each such pad. An XInput pad keeps its player number; SDL pads take the
players that are left, in the order they were plugged in. Xbox pads are always
read through XInput, so none is counted twice. Without the DLL, only XInput pads
are used, as before.

When a player's gamepad is unplugged while playing (or its battery runs out), the game pauses in the menu, which
says so (also when another pad takes its place for longer than a moment); plug it back in and choose Resume. A second pad that was not used in the last minute does not pause the
game.

PlayStation pads (DualShock 4, DualSense) should work but are untested: please
tell us how yours works (Issues > New issue > Controller report). If a pad acts
wrong when the game is started from Steam, turn off Steam Input for the game.

`stick_deadzone` (percent, 0 to 50, default 0) is how far a stick can move from
the centre and still read as centred. At 0 the stick values reach the game as
the pad gives them, as before. Raise it (10 is a good start) if the bike drifts
with the stick let go. Past the deadzone the stick still reaches full travel, corners
included.

Memory card slots 1 and 2 are `memcard1.mcd` and `memcard2.mcd` (standard
128 KB card images) in the working directory. A file there that is not a card
image is never overwritten: it is renamed to `memcard1.mcd.bad` (or `.bad1`,
`.bad2`, ...) and a blank card is started.

Each card write goes to `memcard1.mcd.tmp` first, is flushed to the disk, and
then replaces the card in one step, so a crash or power cut leaves the old card
or the new one, never a mix. Before the first write of each run, the card as it
was is kept as `memcard1.mcd.bak1`; older backups move to `.bak2` and `.bak3`,
and the oldest is dropped. A run whose card matches `.bak1` already makes no new
backup. If a backup file is held open by another program, the card waits as
`.bak1.new` (put in place later), or is kept as `.kept1`, `.kept2`, ... instead.
A restore from the in-game menu copies the chosen backup to `.restoring1` (or
`.restoring2`, ...) first; that copy stays if the restore fails, and the log says
where it is. To undo a bad save, close the game and copy `.bak1` (or
`.bak2`, `.bak3`) over `memcard1.mcd`.

Not available: save states (recompiled code runs on the host call stack, which
cannot be snapshotted).

## Launcher

`launcher/dmlauncher.py` is a small window with a game list at the top (it chooses the game from your disc image) (Python with Tk, or the packed exe) that does the
setup for you on Windows: **Update** downloads the project and a C compiler (about 200 MB) into
folders next to the launcher, **Build** checks your disc image, translates the code and builds
`game/<id>/dmrecomp.exe` (steps that are up to date are skipped), **Play** shows what is ready and starts
the game, and **Settings** edits `game/<id>/dmrecomp.ini`. The launcher makes a **Dave Mirra BMX** folder next to itself: put your .cue and .bin (or a .chd) there and they are found automatically. A .chd (made by MAME's chdman, version 5, with its usual LZMA, Deflate and FLAC compression) is written out once to a .bin and .cue in `work/chd/` (about 330 MB per game, the same bytes it was made from), because the game and the code translator read those; the launcher reads it with plain Python, so nothing else is needed. **Close the launcher when the game starts** is a checkbox on the Play tab. A **Dark mode** checkbox (it starts from your Windows setting) switches the window's colours. Updates never touch `game/`, so settings and
saves are kept. `python launcher/dmlauncher.py status|download|update|build|play|update-launcher`
does the same without a window (a Windows release has no Tk: it only runs these). `sh launcher/build_exe.sh` (needs PyInstaller) packs it into
`launcher/dist/Dave Mirra Freestyle BMX.exe` with its `_internal` folder next to it (one-folder mode: virus scanners flag a
one-file program that unpacks itself at every start more often), which needs no Python installed and holds no game code or
art (its icon, `launcher/icon.ico`, is drawn by `tools/make_icon.py`), so it can be shared; keep the exe and `_internal`
together in their own folder and run the exe. On Linux run the script, `python3 launcher/dmlauncher.py`
(the window needs Tkinter, `python3-tk` on Debian/Ubuntu; `status`, `download`, `build` and `play` work without it). There it
uses the system's compiler and SDL2 instead of downloading a compiler, and says what to install when they are missing.
Tested under WSL from the command line only; the Steam Deck, which has no compiler of its own, is not handled yet.

### RecompLauncher

[RecompLauncher](https://recomplauncher.com) lists the two games as separate entries. Freestyle BMX installs from this
repository's `recomplauncher.json`. Maximum Remix installs from its own repository,
[ADHD-TISM/Dave-Mirra-Maximum-Remix-Recomp](https://github.com/ADHD-TISM/Dave-Mirra-Maximum-Remix-Recomp), whose
releases carry a launcher packed for Maximum Remix alone (`PRODUCT=maxremix sh launcher/release.sh <version>`: the
program `Dave Mirra Maximum Remix`, the files `DaveMirraMaximumRemix-<version>-...` and `products/maxremix/`'s
`recomplauncher.json`); its RecompLauncher setup builds this repository's source at the same version (its own Download
button, like this one's, takes the newest). The launcher in this repository's
releases still offers both games in its own window. Up to v1.2.8 Maximum Remix was a second game in the Freestyle BMX
entry: its saves stay in that entry's `maxremix` folder (Saves and settings); copy that folder into the new entry's
before its first Play to keep them. The old entry's built `maxremix` folders stay in its install until removed by hand.
An AppImage keeps its folders next to itself, so give each package's AppImage a folder of its own.
Releasing Maximum Remix: push this repository's tag first (its setup installs this repository's source at that tag),
then `PRODUCT=maxremix sh launcher/release.sh <the same version>` and attach the files to the same version's release
on the Maximum Remix repository; RecompLauncher reads `recomplauncher.json` from those files. That repository holds
`products/maxremix/README.md` as its README and a copy of this repository's `LICENSE`.
`sh launcher/release.sh <version>` packs `recomplauncher.json` next to the launcher, in one folder named after the
program (`Dave Mirra Freestyle BMX`, or `Dave Mirra Maximum Remix`), so the two games unpacked by hand never share a
folder; RecompLauncher unwraps that folder. On Windows it packs `DaveMirraFreestyleBMX-<version>-Windows-x64.zip`
with `launcher/mkrelease.py` and no program of ours (from v1.2.12; the PyInstaller program before drew 1 to 3 generic
virus-scanner flags): the official Windows embeddable Python 3.12.8, its `pythonw.exe` named after the game
(RecompLauncher will not start a game whose program name is already running), `dmlauncher.py`, `release_tag.txt` and
`product.txt`. Give `PY_EMBED_ZIP=<python.org's python-3.12.8-embed-amd64.zip>`: its SHA-256 and every file in it
are checked. `recomplauncher.json` starts `python/<program>.exe -I {install}/dmlauncher.py ...`; the same file
starts the Linux program, which leaves those first two words out. On Linux it packs `DaveMirraFreestyleBMX-<version>-Linux-x86_64.tar.xz` and, given `APPIMAGE_RUNTIME=<the AppImage type 2
runtime>`, an AppImage of the same files (build it on Ubuntu 22.04 or another system with glibc 2.35 or older, so it runs
on newer ones; the packaged Linux launcher runs the code translator with the system's `python3`, and an AppImage started
by itself keeps its folders next to the AppImage file).
The player picks their disc image there; its setup step runs
`"python/Dave Mirra Freestyle BMX.exe" -I {install}/dmlauncher.py prepare --dmbmx=<.cue> --accept-downloads` (Maximum
Remix: `... prepare --maxremix=<.cue> ...`), which downloads the
compiler and the project only with `--accept-downloads` (a tick on the setup screen), builds the game without a
window and prints `progress <0 to 1> <text>` lines. It checks each disc image first: one that is missing, unreadable,
or another game's prints `wrong-input <input id> <reason>` and exits with 2 before anything is downloaded (a damaged
`.chd` can also show later, while it is written out), so
RecompLauncher's setup screen asks for that disc again. A finished build leaves `game/<id>/prepared`, the file
`prepare.done` names, so RecompLauncher knows the game is built. Play runs `... -I {install}/dmlauncher.py run --game <id>
--disc <.cue> --data <folder> [game options]`, which starts the game, waits for it and exits with the game's own code
(0 when quit, 1 on a fatal error), or with 4 when it cannot start the game (not built, or the disc image has moved).
When RecompLauncher's Close Game ends the launcher, the game closes as by its close button (it is ended 10 seconds later
if it has not).
Its settings are passed as
`--set name=value`. With `--data`, the game keeps its settings, memory cards and logs in `<folder>/<game id>/` instead of
`game/<game id>/`; the first time, the ones already in `game/<game id>/` are copied there (never moved). In
RecompLauncher's Big Picture mode (`RECOMPLAUNCHER_MODE=bigpicture`) the game starts full screen unless a fullscreen
setting is passed on its command line. Started by RecompLauncher (any `RECOMPLAUNCHER_MODE`), the game leaves the
gamepad alone (no buttons, no rumble) while another window has taken the front from it, such as RecompLauncher's overlay;
started any other way, a gamepad also works with the window behind others, as before.
Started without these words, the launcher opens its window, where Python has Tk; the Windows release's Python has none.
Its program started with nothing at all (a double click, or Play after RecompLauncher's setup was skipped) shows a
message that says to add the game in RecompLauncher (`sitecustomize.py` in its `python` folder, which
`launcher/mkrelease.py` adds; the zip's `python312._pth` turns `import site` on for it).

A Windows release: `PY_EMBED_ZIP=<python.org's python-3.12.8-embed-amd64.zip> sh launcher/release.sh <version>`. To
pack the PyInstaller program by hand instead (`launcher/build_exe.sh`), build PyInstaller's bootloader from source
first, so the program does not carry the prebuilt one that virus scanners flag in many other programs:
`sh launcher/build_bootloader.sh` (downloads the pinned PyInstaller source from PyPI, about 4.4 MB, checks its SHA-256
and builds it with Microsoft's compiler), then `PYI_SRC=build/pyinstaller-src-msvc/pyinstaller-6.22.3 sh
launcher/build_exe.sh`. On VirusTotal (test builds, 2026-12-09), such a program still drew 2 flags.

### Recomp Achievements

The game carries [Recomp Achievements](https://github.com/elripalda/RecompAchievements) (`runtime/achievements.c`, the
library in `third_party/rl_achievements` under its own license, see `SOURCE.txt` there): when RecompLauncher starts it,
the launcher's list of memory rules for the game is checked once a frame against the PlayStation's RAM (addresses as
rcheevos counts them: main RAM from `0x000000`, the scratchpad from `0x200000`), and a memory-card file read from its start
counts as a save loaded. Started any other way, the library does nothing. The lists themselves are kept by RecompLauncher;
the ones for these games are in `achievements/` (`dmbmx.json`: 18, `maxremix.json`: 12, on ProQuest progress, Pro Tour
medals and run scores), written by `tools/mkachievements.py`, which notes the RAM layout they read. `tools/achtest.c`
runs a list against `--ramdump` files with the same rcheevos code and says which rules fire on each.

## Packaging

```
sh tools/package.sh "<your image>.cue" [out_dir]
```

extracts the disc, regenerates `gen/`, builds, and writes `dist/` (or
`out_dir`) with `dmrecomp.exe` and a short README. The exe needs only DLLs that
ship with Windows. It contains code translated from your disc, so keep it for
your own use.

If the game stops making progress (no display flips, movie frames, disc reads or drawing
for 10 seconds), the game prints a `[watchdog]` report: the guest's return addresses
and the last BIOS calls. A game that hangs while it still draws is not caught by
that, so the game also prints one `[state]` line per minute of game time (3600
frames; where it is, and how many display flips and movie frames the minute had) and,
when its window is closed, an `[exit]` report of the same kind as the watchdog's.
After a freeze, close the game by its window, not from Task Manager, so that the
`[exit]` report is written. A window that no longer responds to its close button
gives no `[exit]` report; the `[state]` lines before it are what is left then. The
`[watchdog]` and `[exit]` reports end with the memory card's last 256 records (file
calls, and each completion event as it was queued and delivered; a repeated
`[watchdog]` report lists only the records since the report before); a completion event
that is dropped is reported at once on a `[card]` line. The
`[exit]` report was checked on Windows only, not yet on Linux with the game.

An early line of the log names the version the game was built from (the launcher passes it as `DMRECOMP_VERSION`), and
the window title shows it too; a game built from a developer copy says "developer build". In the log's path lines and in what Copy log
puts on the clipboard, your user folder is written as `%USERPROFILE%` (Linux: `$HOME`), so a pasted log does not show
your user name.

Started from the launcher (its window, or `dmlauncher.py play`), the game's messages
are kept in `last-run.log` in the game folder (`game/dmbmx` or `game/maxremix`), and
the run before in `previous-run.log`, so a report is still there after the game is
started again once. A start while another copy of the game still runs gets no log
and leaves the running copy's log alone. On Windows the launcher's console window
option sends the messages to that window instead. Started by itself from a command
line, the game prints them there. The log was checked on Windows with the game, and
on Linux with a stand-in for the game (the files' handling only). Send the log along
with a bug report.

When the game crashes, it makes a folder `crash-YYYYMMDD-HHMMSS` in the game folder with `crash.txt` (the error, where
it happened, with the `addr2line` command that names the function, and where the game itself stood), `dmrecomp.dmp`
(a small minidump for a debugger, Windows only: thread stacks and the module list, about 0.2 MB, up to 17 MB after a stack overflow; it stays on this PC), and copies of `dmrecomp.ini` and `last-run.log`. On
Windows a box then says where the folder is and offers to open it; the game ends with exit code 1. Send that folder
with a bug report. With `DMRECOMP_GFX_TEST` set there is no box. On Linux the folder is written (with a host
backtrace instead of a dump) and the system's own crash handling follows; that path is not tested yet.
`--crash-at FRAME[:null|stack|abort]` crashes on purpose at that frame, to test this. At each start the game keeps the
newest 5 report folders and deletes older ones; a folder with any file of your own in it is left alone.

Test options: `--shot-window` (screenshots show the window contents instead of
the internal picture), `--stats`, `--log-bios`, `--log-sio`, `--turbo`, `--auto-start N`
(press Start every N frames until the script begins), `--shot-every N` (PNG every
N frames), `--wav file` (raw 44.1 kHz stereo s16 dump of the mixed audio) and
`--script "frame:btn,frame:btn,..."` (press a button for 6 frames; buttons are
`u d l r x o s t st se l1 r1 l2 r2`) or `--script-file FILE` (the same list read
from a file). `--set player2=2` mirrors scripted input to player 2 for testing. `--ramdump f1,f2,...` writes the 2 MB
guest RAM at those frames and `--poke frame:addr:val[:size]` writes guest memory.

`--console-cpu` turns off the CPU assist. The game draws a frame every two
vblanks (30 fps) and slows down when a frame's work runs past the second one.
By default, instructions executed between the first and second vblank after a
display flip are charged half the console's time, which removes those dips
without ever letting the game run faster than 30 fps. The libetc VSync wait
loop is excluded (`fullcost` in `games/dmbmx.json`) because its
iteration-count timeout would fire early. `--stats` prints `flips=` (frames
the game showed in the last second).

## Layout

- `tools/recomp.py` — MIPS R3000A to C recompiler (PS-X EXE and raw overlays).
- `tools/regen.py` (`regen.sh`) — regenerates `gen/` for the main EXE, both overlays and the movie player, from a game profile.
- `tools/iterate.sh` — runs the game (in `testrun/`, apart from your saves and settings) and adds any missing function entry to `extra_<module>.txt`.
- `tools/sweep.py` — coverage sweep: scripted runs through every mode, level and menu, each under `iterate.sh`. Works for either game (the one `gen/` was built for). `--card FILE --unlocked` plays each level unlocked on a save, `--probe MODE` writes a contact sheet of the level list; see its header.
- `tools/cardtest.py` — memory card backup check (Windows): `python tools/cardtest.py <C compiler>` builds the backup helpers cut from `runtime/bios.c` with real files, one held open as another program would, and prints ALL PASS.
- `tools/golden.py` — picture regression check. `record` runs 5 fixed scenarios (boot, menus, a ride, the ride at 16:9 and at 32:9) and keeps chosen frames under `testrun/golden/`; `check` runs them again and exits 1 when a frame differs, with the new frame and a red difference picture in `testrun/golden-diff/`. Runs start in an empty folder with default settings, so they repeat exactly. `--renderer gl|vulkan --window` compares what each renderer puts in the window; goldens are kept per renderer. Each run also measures the game thread's work per frame (processor cycles on Windows, CPU time elsewhere; median and 99th percentile over 60-frame blocks, from `--stats`); `check` reports SLOWER and exits 1 when either grew by more than `--time-tolerance` percent (default 25; `--no-timing` skips it), after running the scenario up to 2 more times and keeping the fastest. Between runs of one build the numbers vary by up to about 30%, so this catches large slowdowns only. They depend on the machine: record and check on the same one. The frames are not committed (`*.png` is ignored): record them from a known-good build first. Needs only Python 3.
- `tools/package.sh` — disc image to ready-to-run folder.
- `games/` — one profile and one set of `extra_*.txt` entry-point lists (function pointers, setjmp targets the static analysis can't find) per game.
- `runtime/` — CPU glue and scheduler, HLE BIOS, GPU (software), GTE, CD-ROM, MDEC, SPU, and the host: `host_common.c` (settings, input mapping, presentation, pacing) on top of one platform file, `plat_win32.c` or `plat_sdl.c` (`host.h` is the interface between them).

## Modules

| Module | File on disc | Load address |
| --- | --- | --- |
| main | `SLUS_010.26` | `0x80010000` |
| fr (front end) | `FRTEXT.BIN` | `0x800bbb6c` |
| ai (in-game) | `AITEXT.BIN` | `0x800bbb6c` |
| movie | `PLAYMOV.EXE` | `0x80160000` |

`fr` and `ai` share an address range; the runtime checks which one is in RAM before dispatching.

## Status

**In progress: lower-end hardware.** The 2x and 4x internal resolutions are drawn by the CPU and lag on laptops. `scale_auto` (on by default) now steps the resolution down when the game cannot hold full speed, and the 2x/4x drawing is somewhat faster. More work on slow machines is planned; use `scale = 1` or `2` on a laptop for now.

Boots through the intro movies and the front end into gameplay. Scripted runs
(random pedalling, steering, tricks, pause menu) complete without a missing
function in ProQuest, Session and Freeride, in the Options and Cool Stuff
screens, and in level indexes 0-12 (levels past the first are locked on a fresh
game, so they were loaded with `--poke 1903:80089f54:N`, which overwrites the
selected-level byte just after the level is accepted). Emulation takes about
2 ms per frame in-game. Sound has been checked by ear in hand play (music,
effects, movies). The SPU reverb (the console's echo effect) is emulated and
can be turned off with `reverb = 0`; a scripted run with it on stays unclipped
but its effect on the sound has not been judged by ear. Memory card slot 1 is backed by
`memcard1.mcd` (a standard 128 KB card image, created in the working directory
on first use); slot 2 is `memcard2.mcd`. "Save game" on the Run Finished menu writes a
2-block save, and the next boot reads it back into game memory (checked with a
marked high-score record). In hand play with an Xbox pad, a level unlocked by
completing challenges stayed unlocked after a restart. Anything neither the
scripts nor that play session
did not reach may still stop on a missing function, which `tools/iterate.sh`
adds.
