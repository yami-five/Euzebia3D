# Euzebia3D

Version 1.0.0

Software 3D renderer and demo framework for Raspberry Pi Pico 2, built for demoscene productions.

Core characteristics:
- fixed-point math (`SHIFT_FACTOR = 12`)
- CPU triangle rasterization
- DMA-driven LCD framebuffer upload (`320x240`, RGB565)
- triangle sorting (painter's algorithm) instead of z-buffer

## Current Rendering Approach

The renderer used to rely on z-buffering.
Currently, z-buffer was replaced with triangle sorting due to rendering correctness issues in the previous approach.

What is implemented now in `libs/renderer/renderer.c`:
- back-face culling in screen space
- near-plane clipping in clip space (`z > 0`) with triangle fan reconstruction after clipping
- scene triangle collection with cap `MAX_TRIANGLES_IN_SCENE = 1500`
- depth sort by average triangle depth (far-to-near draw order)
- scanline rasterization with edge stepping and per-pixel lerp
- perspective-correct UV interpolation (`U=u*(1/z)`, `V=v*(1/z)`, `W=1/z`) with clamped sampling
- optional 2x2 texture averaging (box-filter-like), controlled at build time
- per-vertex diffuse lighting with scanline interpolation and intensity clamps

## Project Layout

- `Euzebia3D.c`: Engine API example with scene creation and the main render loop.
- `libs/engine_api`: the public Euzebia3D API; owns engine initialization and delegates calls to internal modules.
- `libs/renderer`: transform + projection + triangle setup/rasterization + triangle sorting.
- `libs/painter`: full framebuffer operations, DMA transfer to LCD, sprites/text/gradient/fade/post-process helpers.
- `libs/meshFactory`, `libs/cameraFactory`, `libs/lightFactory`, `libs/puppetFactory`: object/factory modules for scene and animation elements.
- `libs/arithmetics`: fixed-point arithmetic, vectors/quaternions, trig lookup helpers.
- `libs/hardware`, `libs/display`: low-level board and LCD control.
- `libs/audio_player`: SD/FAT + WAV playback support on Pico and miniaudio-backed WAV playback on Windows; not used in current `main` loop.
- `storage`: embedded models, textures, fonts, sprites, puppets, and post-processing data.
- `assets`: source assets (e.g. OBJ) used for conversion.
- `tools`: Python converters/exporters used to generate embedded asset data.

## Asset Pipeline

Runtime assets are accessed by the engine through its internal storage module, with data defined in `storage/*.c`.

Typical workflow:
1. edit source assets in `assets/`
2. convert/export with scripts from `tools/`
3. update generated data in `storage/*`

## Using the Engine API

Applications should include only `engineApi.h` and keep one
`e3d_EngineContext`. Do not initialize or call the painter, renderer, storage,
or object factories directly.

Minimal scene setup:

```c
#include "engineApi.h"

static e3d_EngineContext engine_ctx;

int main(void) {
  e3d_InitEngine(&engine_ctx);

  e3d_Material *material =
      e3d_Material_CreateTexturedMat(&engine_ctx, 0, 0.0f, 0.0f, false);
  e3d_Mesh *mesh = e3d_Mesh_CreateMesh(&engine_ctx, material, 1);
  e3d_Light *light = e3d_Light_CreatePointLight(
      &engine_ctx, -10.0f, 3.0f, 15.0f, 15.0f, 0xffff);
  e3d_Camera *camera = e3d_Camera_CreateCamera(
      &engine_ctx, 0.0f, 75.0f, 100.0f, 0.0f, 0.0f, 0.0f,
      0.0f, 1.0f, 0.0f);

  e3d_Renderer_SetLight(&engine_ctx, light);
  e3d_Renderer_SetCamera(&engine_ctx, camera);

  for (;;) {
    e3d_Renderer_CleanScene(&engine_ctx);
    e3d_Renderer_AddModelToScene(&engine_ctx, mesh);
    e3d_Renderer_RenderScene(&engine_ctx);
    e3d_Buffer_DrawBuffer(&engine_ctx);
    e3d_Buffer_ClearBuffer(&engine_ctx, 0);
  }
}
```

All public engine-owned types use the `e3d_` prefix. API functions follow the
`e3d_<Module>_<Operation>` naming scheme, for example
`e3d_Painter_Print()` and `e3d_Renderer_RenderScene()`.

### Public API reference

`engineApi.h` is the public entry point and declares the complete API. The
functions below are grouped by their intended use; all take
`e3d_EngineContext *` as their first parameter.

| Area | Public operations |
| --- | --- |
| Engine and buffer | `e3d_InitEngine`, `e3d_Buffer_DrawBuffer`, `e3d_Buffer_ClearBuffer` |
| Renderer | `e3d_Renderer_SetRendererScale`, `e3d_Renderer_SetCamera`, `e3d_Renderer_SetLight`, `e3d_Renderer_AddModelToScene`, `e3d_Renderer_AddPointToScene`, `e3d_Renderer_AddLineToScene`, `e3d_Renderer_CleanScene`, `e3d_Renderer_RenderScene` |
| Camera | `e3d_Camera_CreateCamera`, `e3d_Camera_SetPos`, `e3d_Camera_SetTargetPos`, `e3d_Camera_UpdateCamera`, `e3d_Camera_DeleteCamera` |
| Lights | `e3d_Light_CreatePointLight`, `e3d_Light_CreateDirectionalLight`, `e3d_Light_SetLightPos`, `e3d_Light_SetLightColor`, `e3d_Light_SetLightIntensity`, `e3d_Light_DeleteLight` |
| Materials and meshes | `e3d_Material_CreateDiffuseMat`, `e3d_Material_CreateTexturedMat`, `e3d_Material_DeleteMat`, `e3d_Mesh_CreateMesh`, `e3d_Mesh_DeleteMesh`, `e3d_Mesh_AddTransformation`, `e3d_Mesh_ModifyTransformation` |
| 2D painter | `e3d_Painter_DrawPixel`, `e3d_Painter_DrawImage`, `e3d_Painter_DrawSprite`, `e3d_Painter_DrawBackground`, `e3d_Painter_Print`, `e3d_Painter_FadeFullscreen`, `e3d_Painter_DrawScroller`, `e3d_Painter_DrawPlasma`, `e3d_Painter_DrawRectangle`, `e3d_Painter_DrawLine`, `e3d_Painter_DrawGradient` |
| Puppets | `e3d_Puppetteer_CreatePuppet`, `e3d_Puppetteer_Perform` |
| Debug and audio | `e3d_Debug_BeginFrame`, `e3d_Debug_BeginDrawBuffer`, `e3d_Debug_EndDrawBuffer`, `e3d_Debug_EndFrame`, `e3d_Debug_ResetWindow`, `e3d_Debug_ShowInfo`, `e3d_Audio_PlayWavFile`, `e3d_Audio_IsStorageReady` |

The renderer accepts meshes, `e3d_Point3D`, and `e3d_Line3D`. All three are
stored in one scene queue with a shared primitive limit
(`MAX_PRIMITIVES_IN_SCENE`) and are painted far-to-near. A point contains a
3D position and RGB565 color; a line contains 3D start/end positions and an
RGB565 color. Define them with the types from `engineApi.h`, then submit them
with `e3d_Renderer_AddPointToScene()` or `e3d_Renderer_AddLineToScene()`.

Use `e3d_Camera_UpdateCamera()` after changing a camera's position or target.
For mesh transformations, pass one of `MODEL_TRANSFORM_ROTATE`,
`MODEL_TRANSFORM_TRANSLATE`, or `MODEL_TRANSFORM_SCALE` to
`e3d_Mesh_AddTransformation()`. Colors accepted by painter, material, point,
and line functions use RGB565 (`uint16_t`).

Meshes borrow their materials, so a material may be shared by multiple meshes.
Delete all meshes that reference a material before deleting the material itself:

```c
e3d_Mesh_DeleteMesh(&engine_ctx, &mesh);
e3d_Material_DeleteMat(&engine_ctx, &material);
e3d_Light_DeleteLight(&engine_ctx, &light);
e3d_Camera_DeleteCamera(&engine_ctx, &camera);
```

The delete functions accept pointer-to-pointer arguments and set successfully
deleted object pointers to `NULL`. Deleting a camera or light also detaches it
from the renderer; deleting the active light removes queued triangles that need
it. Deleting a material removes queued scene triangles that reference it.

For CMake consumers, link only the aggregate API target:

```cmake
set(EUZEBIA3D_PLATFORM WINDOWS)
add_subdirectory(path/to/Euzebia3D Euzebia3D)

target_link_libraries(my_demo PRIVATE Euzebia3D_libs)
```

Set `EUZEBIA3D_PLATFORM` before `add_subdirectory()`. A value inherited from
the consuming project takes priority over Euzebia3D's standalone-build
default. Supported values are `WINDOWS` and `PICO` (case-insensitive).

Storage access remains an implementation detail. Its accessor implementation is
centralized in `storage/storage.c`, which includes the generated data sources
from the other `storage/*.c` files.

## Tools

`tools/` contains helper scripts for asset conversion/generation.

Run from repository root:

```bash
python tools/<script>.py
```

Requirements:
- Python 3
- Pillow (`pip install pillow`) for image scripts (`bmp_converter.py`, `texture_converter.py`, `font_exporter.py`)

Scripts:
- `tools/obj_exporter.py`: reads `assets/<fileName>.obj` and prints C arrays for vertices/faces/uv/normals to stdout. Input file name is set in script (`fileName = "..."`).
- `tools/texture_converter.py`: converts `assets/models/<file_name>.bmp` to RGB565 C array and writes `tools/img_converted.txt`. Input name is set in script (`file_name = "..."`).
- `tools/bmp_converter.py`: converts `assets/<sprite_name>.bmp` to RGB565 C array and writes `tools/img_converted.txt`. Input name is set in script (`sprite_name = "..."`).
- `tools/font_exporter.py`: converts `assets/letters.bmp` into packed font data and writes `assets/font_converted.txt`.
- `tools/barrel_distortion.py`: generates barrel distortion lookup table and writes `assets/barrel_dist.txt`.
- `tools/init_sin_cos.py`: generates trig lookup tables and writes `tools/sin_cos_atan.txt`.
- `tools/calc_margin.py`: calculates positions for centered text used by scroller/text layouts.

## Build

Requirements:
- CMake
- C compiler toolchain for selected platform
- for `PICO`: Raspberry Pi Pico SDK `2.3.0` + Pico toolchain for RP2350
- for `WINDOWS`: SDL3 development package and miniaudio header (for example via `vcpkg`)

### Select Platform

Select the active platform with the PowerShell script:

```powershell
.\tools\select_platform.ps1
```

The script asks for Pico or Windows and generates the root `CMakeLists.txt` only
for that platform. For non-interactive use, pass `-Platform Pico` or
`-Platform Windows`. The build scripts select their platform automatically.

Use separate build directories per platform to avoid cache conflicts.

Useful build flags:
- `EUZEBIA3D_DEBUG_STAGE_ENABLED=OFF` compiles out the volatile `*_debug_stage` variables and writes to them.
- `EUZEBIA3D_RENDERER_SHADING_ENABLED=OFF` disables per-pixel lighting/shading.
- `EUZEBIA3D_RENDERER_TEXTURE_FILTER_2X2_ENABLED=OFF` switches texture sampling from 2x2 filtering to nearest texel.
- `EUZEBIA3D_RENDERER_PERSPECTIVE_CORRECT_UV_ENABLED=OFF` uses affine UV interpolation instead of perspective-correct UVs.
- `EUZEBIA3D_RENDERER_SCENE_SORT_ENABLED=OFF` skips scene triangle depth sorting.

### Build for Windows

Configure:

```bash
cmake -S . -B build-windows
```

The Windows output defaults to a resizable 960x720 window. Its initial size
and presentation mode can be selected while configuring:

```bash
cmake -S . -B build-windows -DEUZEBIA3D_WINDOWS_WINDOW_WIDTH=1280 -DEUZEBIA3D_WINDOWS_WINDOW_HEIGHT=720 -DEUZEBIA3D_WINDOWS_FULLSCREEN=OFF
```

Set `EUZEBIA3D_WINDOWS_FULLSCREEN=ON` to use the current desktop in fullscreen
mode. The selected window size does not change the engine's logical 320x240
rendering resolution; SDL scales it while preserving the aspect ratio.

If SDL3 is installed via `vcpkg`, configure with toolchain:

```bash
cmake -S . -B build-windows -DCMAKE_TOOLCHAIN_FILE=C:/Repos/vcpkg/scripts/buildsystems/vcpkg.cmake -DVCPKG_TARGET_TRIPLET=x64-windows
```

With `vcpkg`, install the Windows dependencies first:

```bash
vcpkg install sdl3:x64-windows miniaudio:x64-windows
```

Build:

```bash
cmake --build build-windows --config Release
```

Output target: `Euzebia3D_PC.exe`.

`tools/build_windows.ps1` creates the Visual Studio solution and builds it. Use `-Clean` to recreate `build-windows` from scratch.

### Build for Raspberry Pi Pico

Configure:

```bash
cmake -S . -B build-pico -DCMAKE_BUILD_TYPE=Release
```

Build:

```bash
cmake --build build-pico
```

Output target: `Euzebia3D.elf` (plus additional Pico outputs, including UF2).

`tools/build_pico.ps1` builds the firmware and copies the UF2 to a connected Pico in BOOTSEL mode. Use `-Clean` to recreate `build-pico`; `tools/debug_pico.ps1` builds the Debug variant and starts OpenOCD/GDB.

Notes:
- `PICO_BOARD` is set to `pico2` in `CMakeLists.txt`.
- Selecting the Pico DVI backend also enables PSRAM auto-detection. DVI requires
  at least 153600 bytes of PSRAM for its RGB565 scanout framebuffer.
- `pico_vscode.cmake` is auto-included when present at `~/.pico-sdk/cmake/pico-vscode.cmake`.

## Practical Notes

- `e3d_Renderer_SetRendererScale(...)` controls internal render resolution scaling. The engine initializes it to `1` (full `320x240` internal rendering).
- The painter uses a full framebuffer (`BUFFER_SIZE = 153600` bytes) and streams it via DMA in chunks.
- Triangles crossing the near plane are clipped before perspective divide; geometry fully behind camera is rejected.
- With triangle sorting, intersecting geometry can still produce painter-order artifacts in edge cases.

## Third-Party Code

`libs/audio_player/fatfs` contains FatFS R0.15a by ChaN. FatFS is redistributed under the license notice included in its source files.

When redistributing FatFS source, keep the copyright notice, redistribution condition, and warranty/liability disclaimer from the FatFS files.
