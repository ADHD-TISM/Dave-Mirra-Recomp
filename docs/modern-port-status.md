# Modern port status

Where dmrecomp stands against `docs/modern-port-checklist.md`.
Section numbers match the checklist. Status as of main `ec4a982` (2026-12-14, after tag v1.2.13; nothing of it pushed), taken from the README, project notes and commits.

Shipped since the last refresh (`ad36e7f`, v1.2.8):

- v1.2.9: Maximum Remix split into its own RecompLauncher entry and repo.
- v1.2.10 (tagged, never published): drawing on worker threads at every scale (2feb49f); one-folder zips and tar.xz; setup step with wrong-input for a bad disc and a `prepare.done` marker.
- v1.2.11: recompiler rebuilds only changed code and finds all missing functions in one run; MIPS speed-up.
- v1.2.12: the Windows zip has no PyInstaller program; the signed Python runs the launcher (VirusTotal scan 2026-12-11: zip 0 of 64, every inner file clean).
- After v1.2.13 (local, not released; list in `work/release-next-contents.md`): 8x and `match`, sharp bilinear, vertex precision, FXAA, PlayStation names for pad controls, Controller report form, Copy log, About page, screenshot key, monitor picker, log levels, version in the log and title, small minidump, `THIRD_PARTY_LICENSES.md`.
- v1.2.13: Windows sound underrun fix (waveOut cushion and rate steering, CD/XA ring reserve), ported from N2O; no underrun in a 45 s intro run, not checked by ear in Dave Mirra.

| Mark | Meaning |
|------|---------|
| Done | Built and checked. |
| Partial | Some of the section exists. The "Missing" column lists the rest. |
| None | Not started. |
| Blocked | Not possible with the current design. |
| On hold | Stopped at the user's word. Do not start without asking. |

## P0

| # | Section | Status | Have | Missing |
|---|---------|--------|------|---------|
| 1 | Settings menu | Partial | Overlay menu (Escape, `back+start`), game pauses, live scale/filter/aspect/FSR/widescreen/fullscreen/rumble/volume/vsync, writes only changed lines, Undo changes (to when the menu opened), Reset to defaults (the menu's own settings), Open log folder, Exit game; two pages plus a Controls page (one key and the gamepad control per button, steal and swap, Default controls, Undo covers it); More page: Monitor (by name, next start), Copy log (this run's log to the clipboard; not run by hand yet), About (version, licences) (2026-12-14); pad controls shown with PlayStation names, also in the launcher | Controls page not tried by hand (scripted tests only); several keys per button only in the launcher; mouse and pad_menu not in the menu; performance page, HUD-free screenshots check |
| 2 | Graphics API | Partial | Vulkan and OpenGL presentation; `gpu_gl` GPU renderer (prototype; played by hand on AMD only; scripted runs on one laptop's NVIDIA and Intel chips at `2abdd12`, 2026-11-22, not repeated since, see `docs/renderer-roadmap.md`); GDI fallback; scale 1 pixel-identical | D3D12 (declined before as pointless for a CPU renderer); NVIDIA/Intel hand tests and a rerun on current code; GPU renderer out of prototype |
| 3 | Display and window | Partial | Windowed, exclusive fullscreen (`fullscreen_size`), window size; `vsync` setting (Vulkan and OpenGL only, not the plain window; off by default; Vulkan mailbox, else FIFO; OpenGL swap interval; in the menu, the launcher and RecompLauncher): tearing gone with it on, checked by hand on a 3440x1440 monitor (Vulkan, FIFO: AMD on Windows has no mailbox). With it on, `scale_auto` does not lower the scale; when it waits for the refresh (Vulkan FIFO or OpenGL; mailbox does not wait), below about 60 Hz the game slows and the sound gets gaps, and at any refresh rate fast-forward is capped at 8x the refresh rate; monitor picker by the monitor's own name (`monitor`, menu row, launcher; Windows; checked on 2 monitors, 2026-12-14) | Borderless mode, VRR, adaptive vsync, frame cap, HDR: not checked |
| 4 | Resolution scaling | Partial | Internal 1x/2x/4x/8x and `match` (with `gpu_gl = 1` the exact size of the picture in the window, `runtime/pic_scale.h`, checked by `tools/matchtest.c`, not yet played by hand; else the largest that fits a 4:3 picture's height in the window, capped at the display backend's picture limit; 2026-12-12), `scale_auto`, FSR 1, `integer_scale`, nearest/smooth (smooth is bilinear)/sharp-bilinear (OpenGL shader, Vulkan two blits; the plain window shows it as smooth; 2026-12-12), `vertex_precision` (PGXP-like: 3D corners keep the GTE's eighth of a pixel above 1x, from a per-frame table keyed by screen word; 2026-12-12; motion not checked by eye); vertex precision only in the 3D slots, and not for corner words the HUD part draws (2026-12-14, Codex review); OpenGL places the picture in whole pixels with odd bars. Known limit: with precision above 1x, the console picture (vram) pass rounds near-clip split rows down | separate 2D scaling (sprites and movies are enlarged as blocks); 8x not played by hand (Maximum Remix ridden at 8x in a scripted run 2026-12-12: shrunk by 2 it matches 4x, mean difference 2.4/255) |
| 5 | Widescreen | Partial | 16:9, 16:10, 21:9, 32:9 (menu, F10, both launchers, golden scenario); near-plane clipping with widescreen on (`runtime/near_clip.h`): walls and fences beside the camera drawn whole instead of missing or misshapen; Hor+ via GTE squeeze; HUD squeezed to centre; view cone widened; sky extended | Near-plane clipping checked on every level of both games (so far, Maximum Remix: `vertex_y` [120, 1] as in Freestyle, found in its vertex routines; checked on the Carnival route (a scratch run by an earlier session: no script or result is kept in the repo) at 32:9 against a build without it, and 4:3 identical in 28 of 28 frames; rechecked 2026-12-02 along the golden scenarios' input route (a scratch run, not `golden.py`: a frame every 300 from 3600 to 8400, 17 frames each): 4:3 identical in 17 of 17 frames; at 32:9, 9 of 17 frames differ: the 3 largest were looked at (a tent wall drawn whole, a box and a ledge beside the camera in true shape), the other 6 were not; played by hand on 2026-12-02 with the widescreen settings cycled, no near-clip faults seen, not every level; Freestyle: checked on the Greenville golden route, the level intro and by hand in Greenville (the game's flag bits in vertex words fixed 2026-11-30), not every level); FOV slider; HUD anchoring (left/right) instead of squeeze. Draw-order faults past the 4:3 edges: at 32:9 in Freestyle, in the back yard of the "hit the four electric boxes" goal, a raised patch of ground behind the right-hand fence is drawn over the fence as a grass-coloured shard (seen by hand 2026-12-05, traced in F12 polygon dumps: the game's own draw order, corners as the console placed them, not near clipping or the renderer; at 4:3 that patch is off screen). A fix would need a depth test for 3D polygons; not started. Distance pop-in at the edges is on hold (scrapped by the user 2026-11-24) |
| 9 | Save files | Partial | Card slots 1 and 2 as standard `.mcd` images; bad files renamed to `.bad`; `--data` folder; atomic write flushed to disk (about 3.5 ms per save, up to 17 ms for a run's first save with its backup, measured 2026-12-03 on one machine, a scratch run); 3 rotating backups (`.bak1`–`.bak3`, one per run that saves); restore from the menu (Card backup: asks first, keeps the replaced card as `.bak1`, closes the game) | Saves under the user profile by default; restore not tried by hand with a real save. Save states: blocked (guest runs on the host stack) |
| 10 | Controllers | Partial | XInput pads, player 2, DualShock rumble, key and mouse remap, `pad_*` remap, `pad_menu`, tap hold; `stick_deadzone` (round, rescaled, launcher setting); SDL gamepads on Windows when `SDL2.dll` is beside the exe; the launcher downloads SDL 2.30.9 (pinned) only during setup, with consent, and places it with `README-SDL.txt` after each build (a build never downloads); RecompLauncher deadzone slider; our menus and the launcher name pad controls as on a PlayStation pad; README says PlayStation pads should work but are untested, Steam Input line; GitHub Controller report form (2026-12-14); hand-test sheet `work/hand-test-controllers.md` (2 Xbox pads, not run yet) | A real PlayStation/Switch pad test; profiles, glyphs, hot-plug check, analog mode (left stick acts as d-pad) |
| 11 | Optimizations | Partial | CPU assist holds 30 fps, `--fullcost` for the game's own VSync loop, hi-res worker threads, `--stats`; triangle drawing reworked 2026-12-03 (turbo golden route 13.8 s to 11.8 s at 1x, 44.7 s to 37.1 s at 4x on one machine (commit a001d40), frames byte-identical at 1x, 2x and 4x) | Frame-time graph in the menu, measured 99th percentile, shader cache (GPU renderer) |
| 11 | Multithreaded rendering | Partial | Polygons and sprites drawn by worker threads at every scale, the console picture (vram) included (2026-12-05): each worker owns interleaved row bands, and the queue drains before a command would read a vram block a queued one writes or the other way round, so frames stay byte-identical (82 of 82 at 1x, 2x and 4x, and at 32:9; goldens). Turbo ride route, game thread plus host per display frame, fastest of 5 on a Ryzen 7 7800X3D: 1x 2.18 to 1.05 ms, 2x 3.30 to 1.98 ms, 4x 6.28 to 4.35 ms (texels reused along a span at 2x/4x, present converts a row in one vectorisable loop); queue flushed at present, copy and scale change; when threads cannot start, the started ones (or the game thread alone) draw it, tested with `DMRECOMP_GFX_TEST=workersN` (frames identical with 0, 2 and 3 threads against all 8 started on that machine) | Game/render thread split, thread-count setting, multi-thread command recording (GPU renderer), sanitizer run |
| 14 | Disc handling | Done | Serial check, Redump hashes, `.cue`/`.bin`/`.chd`, ISO refused with a reason, two games by profile; RecompLauncher setup step reports a wrong or bad disc as wrong-input with the disc wanted (v1.2.11) | Rev 1 of BMX untested |
| 15 | Logging and crashes | Partial | `last-run.log` and `previous-run.log` per game; on a crash a `crash-<time>` folder with `crash.txt`, minidump, settings and log copy, and a dialog that opens it (Windows, tested with null write, stack overflow and abort); "Open log folder" in the menu; the newest 5 crash folders kept, older ones deleted at start (a folder with other files left alone); minidump small (about 0.2 MB; about 17 MB after a stack overflow; 2026-12-14); Copy log (not run by hand yet: the scripted tests leave the clipboard alone); `log_level = verbose` (RecompLauncher: Log detail); version in the log and window title (`DMRECOMP_VERSION` from the launcher) | "Open log folder" not tried by hand (test runs only log it); Linux path untested |
| 16 | Regression tests | Partial | `--script`, `--shot-every`, `tools/sweep.py`, `tools/iterate.sh`, `nopad` mode (pads, mouse buttons and keys not read), launchertest 208/208 (2026-12-12); `tools/golden.py` record/check: 5 scenarios, frames repeat exactly, difference pictures, per-renderer window goldens (gl, vulkan); frame-time check (game-thread cycles per frame, median and 99th percentile per scenario, SLOWER past 25% after 3 tries) | A steadier frame-time measure (cycles vary up to about 30% between runs of one build); goldens for Maximum Remix (the scenarios run on it with `--exe` and `--game maxremix`, but their route is the Freestyle one, not checked to reach the same screens on Remix, and none are recorded); a CI job (goldens and times are local, not committed) |
| 17 | Config versioning | Done | `config_version` (now 3), backup to `.v<N>.bak`, step-by-step migration, newer files left alone, number settings clamped on load and the clamped value written back (warned once); launcher writes and keeps the line | — |
| 18 | Licences | Done | `THIRD_PARTY_LICENSES.md` (repository and fetched parts, Khronos MIT notice), About page in the menu (2026-12-14) | — |

## P1

| # | Section | Status | Have | Missing |
|---|---------|--------|------|---------|
| 6 | Anti-aliasing | Partial | Supersampling through `scale`; `antialias = fxaa` (one pass at the internal picture's size before it is enlarged; OpenGL and Vulkan, where Vulkan can draw into images; 2026-12-12; not played by hand) | SMAA, MSAA; FXAA in the plain window |
| 7 | ReShade | None | — | Depth buffer without HUD. Needs the GPU renderer; the CPU renderer has no depth to give |
| 12 | Audio | Partial | Master volume, SPU reverb, SDL resampler; Windows waveOut starts after a 3072-frame cushion and steers the queue toward it, CD/XA waits for about 0.1 s of sound after its ring runs empty (v1.2.13; queue 2525 to 3963 frames in a 45 s intro run, no underrun; not checked by ear) | Music/SFX buses, device picker |
| 13 | Quality-of-life | Partial | Fast-forward key, `skip_intro`, clean Exit, screenshot key (F12, `key_screenshot`: the window's picture without our menu, at the window's size with OpenGL or Vulkan; the plain window saves the internal picture; 2026-12-14) | Screenshot without the game's HUD; accessibility options |
| 19 | Packaging and updates | Done | Launcher builds from the disc, self-update (except the Windows zip's launcher, which RecompLauncher or a new zip updates), Windows zip (one folder; the signed embedded Python runs the launcher, no PyInstaller program, since v1.2.12), Linux tar.xz and AppImage, RecompLauncher json with a setup step, one entry per game (Maximum Remix in its own repo since v1.2.9), `.recomp.json` | — |
| 20 | Linux and Steam Deck | On hold | Builds under WSL, AppImage | Real hardware. Paused at the user's word 2026-11-23 |
| 21 | Input latency | None | — | Measurement, low-latency mode |
| 22 | Per-game patch database | Partial | `games/<id>.json`: `patches` (checked replacements), `view_cone`, `hud_slot`, `sky_slot` | Menu toggles per patch, descriptions |
| 23 | Texture replacement | None | — | Texture hashing, pack loader, dump mode |
| 24 | Localization | None | — | String files, fonts |

## P2

| # | Section | Status | Notes |
|---|---------|--------|-------|
| 8 | Ray tracing and GI | None | Needs the GPU renderer plus world-space geometry from the GTE. Largest item |
| 25 | Mod loader | None | Would build on texture replacement and `patches` |
| 26 | Photo mode | None | Needs a free camera in the game's camera record |
| 27 | Frame generation | None | Needs motion vectors and depth: GPU renderer first |
| 28 | Online play | Blocked | Rollback needs save states, which are blocked |
| 29 | Platform integration | Partial | Recomp Achievements (ProQuest lists) done; Steam Input not used |

## Suggested first steps

Small P0 gaps, in build order:

1. ~~Config versioning (17).~~ Done.
2. ~~Crash minidump and crash dialog (15).~~ Done on Windows.
3. ~~Atomic memory-card writes with 3 backups (9).~~ Done.
4. ~~Golden-image regression compare (16).~~ Done.
5. ~~Controller deadzones and SDL gamepads (10).~~ Done; SDL pads still need a hand test with a PlayStation or Switch pad.
6. ~~32:9 widescreen (5).~~ Done as a setting; the edge culling (on hold) limits how good it looks.

Next small gaps:

7. ~~Clamped settings written back (17).~~ Done.
8. ~~Open log folder and old crash folder clean-up (15).~~ Done.
9. ~~Frame-time regression check (16).~~ Done.
10. ~~Undo changes and Reset to defaults in the menu (1).~~ Done.
11. ~~Restore a card backup from the menu (9).~~ Done.
12. ~~Controls page in the menu (1).~~ Done; needs a hand test.
13. ~~Near clipping for Maximum Remix (5).~~ Done; played by hand 2026-12-02 (not every level).

~~When able: multithreaded rendering (11).~~ Done 2026-12-05 for the CPU renderer.

Main item now (the user's word, relayed by the release session 2026-12-12): resolution scaling (4), then anti-aliasing (6). In order:

14. ~~8x internal scale and "match output".~~ Done 2026-12-12.
15. ~~Sharp-bilinear output filter.~~ Done 2026-12-12. Found on the way: OpenGL placed the picture half a pixel off when the bar height (window height minus picture height) was odd, for every filter; fixed 2026-12-14 (1bdf080).
16. 2D layers (sprites, movies) scaled apart from 3D. **Waits on the user's decision**: sprites and movie frames have no detail beyond 1x, so this means choosing a smoothing filter for them, and smoothing tiled sprites and fonts makes seams at tile edges (the acceptance asks for none).
17. ~~Vertex precision (polygon wobble, cracks, seams, sprite gaps).~~ Done 2026-12-12 (`vertex_precision`). Sprites are whole-pixel rectangles drawn as blocks, so they have no gaps to close. Not done: true-perspective texture mapping (PGXP's other half), wobble not judged in motion by hand.
18. ~~FSR 2/3, DLSS, XeSS: find first whether motion vectors can come from GTE output; report before building.~~ Studied 2026-12-12 (`docs/temporal-upscalers.md`): not without a recompiler change, because nothing ties a corner in one frame to the same corner in the last one. Recommendation: do not build it now. **Waits on the user's decision** if it is wanted anyway.
19. ~~FXAA or SMAA (6).~~ FXAA done 2026-12-12 (`antialias`).

Acceptance (the user's terms, stricter than the checklist): 4x at 3440x1440 holds 60 fps; no seams on UI or fonts at 1x, 2x, 4x and 8x; both games checked.

Acceptance results (scripted, 2026-12-12, not played by hand):

- 4x at 3440x1440, real time, Vulkan: Freestyle 137.4 s and Maximum Remix 137.6 s for 8200 frames (ideal 136.8 s), no scale drop; also with FXAA, and FXAA with sharp bilinear. One run in 6 dropped the scale during a stall from outside the game.
- Seams: the menus at 2x, 4x and 8x (both games) show none on text or sprites; only polygon frame edges differ, by design.
- Found: `scale_auto` counts the catch-up frames after a stall as late, so one stall can drop the scale (old behaviour, not changed).

## Waiting on the owner's decision

- Item 16: a smoothing filter for 2D layers (sprites, movies), which would put seams at tile edges.
- Temporal upscalers (FSR 2/3, DLSS, XeSS): the study says not now.
- The next release: the list is in `work/release-next-contents.md` (local); upload, tag and release are the owner's.
- The odd-bar OpenGL placement (1bdf080) moves the picture half a pixel where the bars are odd, on purpose; say so if it should stay as before.
