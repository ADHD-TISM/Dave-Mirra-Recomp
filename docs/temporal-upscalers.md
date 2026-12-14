# FSR 2/3, DLSS, XeSS: can motion vectors come from the GTE?

Study for checklist item 18 (`docs/modern-port-status.md`), 2026-12-12. Nothing was built.

## Answer

Not without a large amount of new work. The GTE gives the place of every corner in this frame. A temporal upscaler
also needs the same corner's place in the last frame, and nothing here can tell that two corners in two frames are
the same corner. Recommendation: do not build it now. The 2x to 8x picture, FSR 1 and sharp bilinear already
give a clean, stable picture, and the main gain of a temporal upscaler (drawing fewer pixels) is not needed at 4x.

## What a temporal upscaler needs, and what is here

| Input | FSR 2/3, DLSS and XeSS need | What this port has |
|---|---|---|
| Motion vectors | per pixel: where this surface was on screen last frame | per corner: this frame's place only (`gte.c` `rtp`). No corner identity across frames |
| Depth | a depth buffer per pixel | none. The PS1 draws back to front from an ordering table. `SZ3` per corner exists and could be spread across a polygon |
| Jitter | a different sub-pixel camera offset every frame | possible, but not in `rtp` alone: the GTE also projects for menus, and whether a projection belongs to the 3D scene is known only later, when the drawing list is sent (`gpu_3d` in `mem.c`). So the offset would go on the 3D polygons in `gpu.c`, at the fractions `vertex_precision` already keeps |
| Masks | optional: FSR 2 runs without a reactive mask, which only helps with the HUD and see-through surfaces | the 3D slots of the list are known (`gpu_3d` in `mem.c`), but the HUD slots also hold 3D models the game puts in front (`gte.c`), so a mask from the slots alone would mark those too. Each polygon's semi-transparency bit is known when it is drawn (`semi` in `gpu.c`), so see-through surfaces could be marked |
| Where it runs | FSR 2/3: compute shaders, Vulkan or D3D12 (FidelityFX SDK, MIT licence). DLSS: an NVIDIA RTX card and NVIDIA's binary library. XeSS: Intel's binary library, D3D12 or Vulkan | Vulkan backend (`gfx_vk.c`) and the GPU renderer (`gpu_vk.c`). The CPU rasteriser draws into memory and uploads the picture each frame |

## Why corner identity is the hard part

- The recompiled game code loads each model corner into the GTE with a register write (`gte_write(r, v)`). Only the
  value arrives, not the RAM address it came from.
- The game copies the projected screen word into the polygon packet, and the GPU sees only that word
  (`cmd_polygon` in `gpu.c`). The word changes as soon as the object moves.
- So the last frame's place cannot be looked up by the word. A key that lasts across frames would need:
  1. the recompiler to pass the source address of each corner load to the runtime (a code-generator change), and
  2. a way to tell apart the same model drawn twice in one frame: the matrix registers, or the order of draws.
- Without that key, motion could only be guessed by matching corners between frames. That fails on every model
  that turns or deforms, and a wrong vector is worse than none: it smears.

## Other costs

- The CPU rasteriser would write a motion vector and a depth value for every pixel, next to the colour. At 4x that
  is about 3 times the memory traffic of the colour alone. Or the GPU renderer would do it, which is still a prototype.
- The HUD, the sky, movies and fades have no depth or motion and must be kept out of the upscaler's history.
- PS1 textures warp (affine mapping), and semi-transparent polygons are common. Both make temporal upscalers ghost.
- DLSS and XeSS add a closed binary library to a project that ships only open code.

## If it is ever built

1. Recompiler: pass the source address of each corner load; key corners by address and draw order.
2. `rtp`: keep last frame's projection by that key; give motion per corner.
3. Renderer: interpolate motion and `SZ` per pixel in the 3D part of the list only.
4. Jitter per frame on the 3D polygons in `gpu.c` (the 3D slots, `gpu_3d`), not on `OFX`/`OFY` in `rtp`: menus project through the GTE too, and only the drawing list tells the 3D scene apart.
5. FSR 2 in the Vulkan backend first: it is open source.
