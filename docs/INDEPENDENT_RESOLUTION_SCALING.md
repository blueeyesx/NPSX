# Independent Resolution Scaling — NPSX

## Status

Design and renderer investigation only. No scaling behavior or UI has been changed yet.

Target branch: `feature/independent-resolution-scaling`

## Current NPSX rendering path

- The NPSX frontend receives a completed video frame through `Core::videoCb()`.
- `EmuWidget::paintScene()` then presents that frame, optionally through the OpenGL ES path.
- Scaling in `videoCb()` or `paintScene()` affects the completed framebuffer image. It cannot independently scale PS1 sprites and polygons after they have already been composited.
- NPSX currently uses the PCSX-ReARMed GPU Unai renderer (the repository submodule is pinned to commit `6ca39422a41c022ee13d50dc73d5558ed16ae8b7`).

## Renderer-level separation points

In the pinned GPU Unai source:

- Polygon commands are dispatched to routines such as `gpuDrawPolyF`, `gpuDrawPolyFT`, `gpuDrawPolyG`, and `gpuDrawPolyGT`.
- Sprite commands are dispatched to `gpuDrawS` and tile commands to `gpuDrawT`.
- Image/VRAM transfer commands are handled separately by `gpuLoadImage`, `gpuStoreImage`, `gpuMoveImage`, and `gpuClearImage`.
- These primitives ultimately rasterize into the PS1 VRAM framebuffer. The existing renderer's coordinate, texture, blending, mask-bit, and VRAM semantics assume the PS1 VRAM layout.

## Important technical constraint

A real independent-resolution implementation cannot be achieved by simply resizing the final frame or changing the output texture size. Doing so scales all content together.

A high-resolution polygon target also cannot be introduced safely by changing only polygon width/height: PS1 texture lookup, blending, dithering, mask bits, framebuffer reads/writes, image transfers, interlace, and games that render-to-texture depend on native VRAM behavior.

## Proposed implementation stages

1. **Baseline and instrumentation**
   - Preserve the current native renderer as the default and fallback.
   - Add optional counters for polygon, sprite/tile, line, and VRAM-image commands.
   - Confirm the build and runtime behavior before changing rasterization.

2. **Per-game/global settings model**
   - Define independent settings for 2D sprite/tile and 3D polygon paths.
   - Keep defaults at native resolution.
   - Resolve per-game values over global values.
   - Do not alter the existing NPSX UI until the renderer capability and settings behavior are validated.

3. **Renderer prototype**
   - Prototype polygon-only supersampling in a separate experimental path.
   - Keep native PS1 VRAM authoritative for texture reads, blending, mask bits, and transfers.
   - Composite the experimental polygon result with native sprites and other primitives in correct PS1 draw order.
   - If correct ordering or VRAM feedback cannot be maintained, disable the mode for that game and fall back to native.

4. **Sprite/tile path**
   - Investigate a separate sprite/tile target only after polygon behavior is stable.
   - Preserve native texture sampling and exact PS1 coordinate behavior.

5. **Validation**
   - Compare native output against the existing renderer.
   - Test 2D-heavy, 3D-heavy, mixed 2D/3D, transparency, dithering, interlace, render-to-texture, and framebuffer effects.
   - Measure frame time and memory on ARM11-class Symbian devices.
   - Keep the feature opt-in; native remains the performance-safe default.

## Non-goals

- No changes to the existing NPSX UI design.
- No changes to the `main` branch.
- No forced upscaling of the final framebuffer.
- No claim that OpenGL ES automatically makes software-rendered GPU Unai polygons faster; the current GPU presentation path only presents the completed frame.

## Acceptance criteria

- Feature work remains on `feature/independent-resolution-scaling`.
- Native mode remains visually and behaviorally unchanged.
- Global and per-game settings resolve predictably.
- Sprite/tile and polygon scaling can be enabled independently only when the renderer can preserve PS1 ordering and VRAM semantics.
- Unsupported or unstable cases fall back safely to native rendering.


## Frontend settings investigation

The existing frontend already uses Qt `QSettings("NRetro", "NPSX")` in `EmuWidget::loadSettings()` and `saveSettings()`. Current settings are global application settings; there is no existing per-game override layer in the inspected frontend code.

The active game path enters through `EmuWidget::start(path)`, while the core derives a state name from the game's complete base filename. A future per-game key must avoid collisions between different discs or games that share a filename. The implementation should therefore use a stable normalized game identity (preferably a content identifier when available, otherwise a normalized full path plus filename) and a dedicated QSettings group, rather than silently reusing global keys.

Recommended configuration resolution:

1. Load global polygon and sprite/tile settings, each defaulting to Native.
2. Load the current game's optional overrides.
3. For each category, use the per-game value only when its override flag is set; otherwise inherit the global value.
4. If the experimental renderer cannot support a game's rendering behavior, force that category to Native for the session and log the fallback without overwriting the user's saved preference.

No menu identifiers, UI rows, or runtime settings have been added in this stage. This deliberately avoids exposing controls that do not yet affect a correct renderer implementation.


## Build integration constraint

The GitHub Actions workflow checks out `vendor/pcsx_rearmed` as a submodule and builds the ARM11 static core from that pinned source. The inspected workflow does not currently apply a renderer patch to the submodule. Its core cache key includes the submodule state and the existing Symbian/Dynarec/SIO patch inputs.

Therefore, renderer instrumentation or rasterizer changes must be introduced through a reproducible patch step in the workflow (or a deliberate submodule revision), and the core cache key must include every new patch file. Editing only the NPSX frontend cannot change polygon/sprite rasterization. This build integration must be in place before a renderer prototype can be considered buildable.

The game path is available in `EmuWidget::start(path)` before `Core::load()`; per-game settings should be resolved at that point, then applied before the core starts. The current code calls `loadSettings()` and `applySettings()` before loading the selected game, so this ordering must be adjusted carefully when adding per-game overrides. Existing global settings and key mappings must remain backward-compatible.
