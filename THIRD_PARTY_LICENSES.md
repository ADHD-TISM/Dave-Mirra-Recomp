# Third-party code and licences

This project's own code is under the MIT licence (`LICENSE`). The game itself is not included: the launcher builds the
recompiled program from your own disc.

## In this repository

| Part | Where | Licence | Licence text |
|---|---|---|---|
| AMD FidelityFX Super Resolution 1.0 (EASU, RCAS), ported | `runtime/gfx_gl.c`, `runtime/shaders/fsr_easu.frag`, `runtime/shaders/fsr_rcas.frag` | MIT, Copyright (c) 2021 Advanced Micro Devices, Inc. | in the file headers |
| Vulkan headers 1.4.369 (Khronos) | `runtime/vulkan/` (source: `runtime/vulkan/SOURCE.md`) | Apache-2.0 or MIT, per file (each file's SPDX line) | `runtime/vulkan/LICENSE.md` names them and links to the full texts; this project uses the headers under MIT: the notice is below |
| Recomp Achievements | `third_party/rl_achievements/` | Recomp Achievements License 1.0 | `third_party/rl_achievements/LICENSE` |
| rcheevos (RetroAchievements) | `third_party/rl_achievements/third_party/rcheevos/` | MIT | its `LICENSE` |
| MD5 code in rcheevos (L. Peter Deutsch, Aladdin Enterprises) | `rcheevos/src/util/md5.c` and `md5.h` there | its own zlib-style notice: keep the notice in source copies, mark altered versions | in the two file headers |
| cJSON | `third_party/rl_achievements/third_party/cjson/` | MIT | its `LICENSE` |

FXAA (`runtime/shaders/fxaa.frag` and `fxaa_src` in `runtime/gfx_gl.c`) is this project's own code, written after the
published FXAA method by Timothy Lottes; no code was copied.

## Fetched or shipped, not in this repository

| Part | When | Licence |
|---|---|---|
| SDL 2.30.9 (`SDL2.dll`) | downloaded by the launcher's setup step with your consent, Windows; placed beside the game with `README-SDL.txt` | zlib |
| llvm-mingw 20261104 (clang and a MinGW-w64 sysroot) | downloaded by the launcher to build the game | LLVM: Apache-2.0 with LLVM exception; MinGW-w64 runtime and winpthreads: their own permissive licences (texts in the download) |
| Python 3.12.8 embeddable | shipped in the Windows zip to run the launcher; a launcher built as one program (PyInstaller, as before v1.2.12) downloads it to run the code translator | Python Software Foundation License |
| Zig 0.17.1 | downloaded by the launcher on Linux (Steam Deck) when the system has no C compiler or no `sdl2-config` | MIT (the compiler); its bundled libraries carry their own licences (texts in the download) |
| SDL 2.30.9 header files | downloaded with Zig, to build against the system's SDL2 | zlib |
| MinGW-w64 runtime | linked into the game when built with MinGW | as above |

The licence texts of fetched parts come with each download. CHD discs are read with Python's own `lzma` and `zlib`.

## Vulkan headers: MIT notice

Copyright 2014-2026 The Khronos Group Inc. (`vk_platform.h`)
Copyright 2015-2026 The Khronos Group Inc. (the other headers)

Permission is hereby granted, free of charge, to any person obtaining a copy of this software and associated
documentation files (the "Software"), to deal in the Software without restriction, including without limitation the
rights to use, copy, modify, merge, publish, distribute, sublicense, and/or sell copies of the Software, and to permit
persons to whom the Software is furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all copies or substantial portions of the
Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE
WARRANTIES OF MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE AUTHORS OR
COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR
OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.
