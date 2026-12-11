# Dave Mirra Freestyle BMX: Maximum Remix — PC recompilation

A static recompilation of Dave Mirra Freestyle BMX: Maximum Remix (PlayStation, USA, SLUS-01347) for Windows and
Linux, built on your own machine from **your own disc image**. No game code or assets are in this repository or its
releases.

This repository holds the releases of Maximum Remix's own launcher, each with its `recomplauncher.json`, so
[RecompLauncher](https://recomplauncher.com) lists it as a game of its own. The source code, the issue tracker and the
full documentation are in the main project:
**[ADHD-TISM/Dave-Mirra-Recomp](https://github.com/ADHD-TISM/Dave-Mirra-Recomp)**, which also covers Dave Mirra
Freestyle BMX.

## Install

- **With RecompLauncher:** add Dave Mirra Freestyle BMX: Maximum Remix, pick your disc image (the `.cue` with its `.bin`
  tracks, or a `.chd`), and let its setup step download the build tools and build the game.
- **By hand on Windows:** from v1.2.12 the zip holds no program with a window, only the launcher file and the
  official Python that RecompLauncher runs it with (signed by the Python Software Foundation, which virus scanners
  trust far more than the program it replaces). Install Python 3 from [python.org](https://www.python.org/downloads/),
  unpack the zip (one folder, `Dave Mirra Maximum Remix`) and run `dmlauncher.py` in it. Releases up to v1.2.11 had a
  program, `Dave Mirra Maximum Remix.exe`, that does the same. Updating such an install by hand: delete its old
  program and `_internal` folder, then move the new folder's contents into it; your `tools`, `project`, `work`, `game`
  (saves and settings), `launcher.json` and `Dave Mirra BMX` folder stay.
- **By hand on Linux:** put the `.AppImage` in a folder of its own and run it (it keeps its files next to itself), or
  unpack the `.tar.xz` (it holds the folder `Dave Mirra Maximum Remix`) and run `Dave Mirra Maximum Remix` there.
  Updating a `.tar.xz` install from v1.2.9 or older: unpack the new one somewhere else, then move the new folder's
  contents into your old folder, replacing the old program.

The launcher downloads the build tools and the project's source into its own folder, builds the game from your disc
and starts it.

The settings, controls, known issues and how it works are described in the main project's
[README](https://github.com/ADHD-TISM/Dave-Mirra-Recomp#readme). Report problems there.

## Versions

Each release here has the same version number as the main project's release it is built from. RecompLauncher's setup
builds exactly that project version; the launcher's own Download button takes the newest one.

## Moving from the combined entry

Up to v1.2.8, Maximum Remix was a second game inside the Dave Mirra Freestyle BMX entry. Its saves and settings stay in
that entry's folder. To keep them, before you first play in this entry: open **Saves and settings** in the old entry,
copy its `maxremix` folder, then open **Saves and settings** here and paste it there.

## Licence

MIT, as the main project. See [LICENSE](LICENSE). You need your own copy of the game; this project is not affiliated
with its publisher or developer, and Dave Mirra Freestyle BMX is their trademark.
