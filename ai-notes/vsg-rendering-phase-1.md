# Rendering phase 1 for VulkanSceneGraph

See the [renderer migration roadmap](vsg-rendering-roadmap.md) for subsequent phases, build options and current status.

VulkanSceneGraph (VSG) is the chosen future client renderer. Phase 1 keeps the existing OpenSceneGraph (OSG) and OpenGL client as the reference while Oblivion world support is built. No Vulkan SDK, VSG library, runtime switch, or new Luau API is required for this phase.

## Where the code now separates

- [Render data](../components/render/scene.hpp) uses C++ values and borrowed spans. It has no graphics, NIF, Jolt or game headers. [NIF extraction](../components/nif/renderdata.cpp) reads an already parsed file. [OSG conversion](../components/sceneutil/renderdata.cpp) owns all array copies, texture format mapping, uniform names and view/projection conventions for this path.
- The `NiGeometry` path covers triangles, strips, lines, remapped skin partitions, normals, tangents, bitangents, colors and multiple UV sets. The OSG adapter selects the UV set per texture stage and falls back to set zero when available. Static material parameters, external texture paths, flip-controller slots and embedded image data are exposed independently. Palette expansion and GPU format selection remain backend operations.
- Mesh attributes are packed 32-bit floats. Indices are 16-bit and relative to the original mesh. A mesh view borrows the parsed vectors. A texture view may borrow a filename, pixels or a palette. Finish copying those buffers before releasing the asset. A future asynchronous VSG uploader must retain the parsed file or own the copied data until the upload is complete.
- [Light conversion](../components/sceneutil/lightcommon.cpp) maps TES3 and TES4 light colors, radii and flags into `Render::Light`. The OSG light adapter still handles attenuation, negative light shading, animation and attachment.
- [Camera](../apps/numidium/mwrender/camera.cpp) publishes a world-space eye, forward and up vector. [RenderingManager](../apps/numidium/mwrender/renderingmanager.cpp) supplies vertical FOV in degrees, clip distances, resolution and pixel offset. OSG keeps conventional depth for culling even when drawing with reversed Z. VSG should build its own matrices from these inputs.
- [CollisionShapeManager](../components/resource/collisionshapemanager.cpp) routes NIF files to the independent [collision loader](../components/nif/collisionloader.cpp). It does not build render meshes to generate Jolt shapes. The [OSG collision adapter](../components/resource/osgcollision.cpp) handles the existing non-NIF fallback for the client, navigation and collision tool. Its named hidden collision subtree and traversal-mask behavior are preserved. Shared math types and statistics still use OSG.
- [Resource loading](../components/resource/scenemanager.cpp) continues to build OSG scenes. The parsed NIF remains the common input to rendering and collision. For Imperial Prison work keep reference identity, placement transforms, door destinations and collision ownership outside either renderer. The authoritative server should never require a graphics context.

## Remaining dependency inventory

Snapshot taken during phase 1 from `1d13c8adfb` plus the changes here. Counts are files with textual matches in recursive `.cpp` and `.hpp` scans. OSG counts cover OSG-family includes or namespaces. GL counts cover `GL_*`, `glXxx(...)`, `SDL_GL_*` and `SDL_WINDOW_OPENGL`. Columns overlap and include comments and math types. For example, the GL match in `components/nif` is a comment describing blend flags.

| Area | Files | OSG | GL | Main work still tied to the backend |
|---|---:|---:|---:|---|
| components/render | 1 | 0 | 0 | Keep the shared types independent |
| components/nif | 34 | 20 | 1 | Parsed vector and transform storage |
| components/nifosg | 10 | 10 | 1 | Node hierarchy, animation controllers, skinning, particles, shader properties and BSGeometry |
| components/resource | 36 | 34 | 4 | Node and image caches, loading, statistics and non-NIF collision fallback |
| components/sceneutil | 99 | 88 | 23 | OSG conversion, depth, shadows, lights, culling, render targets and scene updates |
| components/shader | 6 | 6 | 3 | Shader generation, program and state management |
| components/terrain | 28 | 26 | 5 | Paging, buffers, materials and composite map generation |
| components/esmterrain | 3 | 2 | 1 | Terrain storage and texture formats |
| components/sptosg | 2 | 2 | 0 | Tree geometry |
| components/stereo | 8 | 8 | 3 | Stereo cameras and buffers |
| components/sdlutil | 16 | 10 | 3 | GL context, window and presentation |
| components/myguiplatform | 14 | 8 | 2 | MyGUI texture and draw integration |
| components/physics | 21 | 10 | 0 | Shared math and navigation inputs |
| apps/numidium/mwrender | 98 | 86 | 19 | Render passes, actors, animation, weather, sky, water, previews and post-processing |
| apps/numidium/mwluav2 | 109 | 16 | 0 | Native UI renderer, viewports and render textures |
| apps/numidium/mwphysics | 24 | 15 | 0 | Debug view, transform access and import bridge |
| apps/numidium/mwgui | 150 | 10 | 1 | Legacy UI and video |
| apps/numidium including the above subdirectories | 882 | 243 | 21 | Viewer, startup, window ownership and frame loop |
| apps/opencs | 478 | 56 | 6 | Qt viewports and editor rendering |

For the VSG port, begin with a static interior and an identical camera in both clients. Compare geometry, UVs, light placement and material colors before adding animation or exterior rendering. Keep [the Luau UI boundary](../apps/numidium/mwluav2/layoutengine/myguirenderer.cpp) stable for fonts, video, previews and input. The [SDL window](../components/sdlutil/sdlgraphicswindow.cpp), [viewer](../apps/numidium/engine.cpp), shaders and resource lifetime still require a native VSG implementation. Keep editor and tool dependencies visible when retiring OpenGL.

## Repeating the checks

From the repository root on Windows, use the installed original game data and the shared RelWithDebInfo build. The regular render test uses synthetic data without the games. The two optional archive commands read the installed BSAs in place.

```powershell
cmake --preset msvc2026-x64
cmake --build --preset relwithdebinfo --target numidium numidium-render-test
ctest --preset relwithdebinfo -R numidium-render-data --output-on-failure
$bin = (Resolve-Path build/msvc2026-x64/RelWithDebInfo).Path
New-Item -ItemType Directory -Force ai-tests/render-phase1 | Out-Null
Push-Location ai-tests/render-phase1
& "$bin/numidium-render-test.exe" 'C:/Steam/steamapps/common/Morrowind/Data Files/Morrowind.bsa' 'meshes/'
& "$bin/numidium-render-test.exe" 'C:/Steam/steamapps/common/Oblivion/Data/Oblivion - Meshes.bsa' 'meshes/'
python -B ../../scripts/test_render_baseline.py --numidium "$bin/numidium.exe" --data 'C:/Steam/steamapps/common/Morrowind/Data Files'
python -B ../../scripts/test_oblivion_title.py --numidium "$bin/numidium.exe" --data 'C:/Steam/steamapps/common/Oblivion/Data'
Pop-Location
```

The [headless test](../apps/components_tests/render/testrenderdata.cpp) checks ownership, primitive ordering, UV fallback, material and texture interpretation, light records and projection. It deliberately supplies a truncated mipmap and expects rejection. The archive scan counts CPU-side conversions. It does not certify that every file renders accurately in a world.

| Archive | NIF files | Meshes | Primitive sets | Materials | Texture bindings |
|---|---:|---:|---:|---:|---:|
| Morrowind.bsa | 5,798 | 29,886 | 29,886 | 12,400 | 19,372 |
| Oblivion - Meshes.bsa | 8,032 | 35,916 | 36,300 | 30,874 | 30,149 |

## Morrowind reference scenes

The [benchmark script](../scripts/test_render_baseline.py) starts isolated single-player worlds using Morrowind.esm and available stock archives. It waits for world entry, skips 180 frames and measures 300 uncapped `PreRender` intervals at 1280 × 720. It then captures the save preview and leaves the JPEGs, summary JSON, client logs and OSG traces under the printed `ai-tests/render-baseline-*` directory. Timing excludes the save. These are whole client frame intervals. The save previews are downsampled. The test pins the engine seed to 42 and sets the private exterior presentation to clear weather with a fixed wind direction. Actor positions, torch flicker, sky and water can still vary.

Measured on Windows x64, RTX 3080, driver 621.01, OSG 3.6.5, RelWithDebInfo. The reference executable used the affected translation units from 1d13c8adfb relinked against the same local dependencies. The run order was reference, current, current, reference with fresh profiles each time. Earlier exploratory runs included random rain and concurrent compilation and are excluded from the comparison.

| Run | Guild median ms | Guild p95 ms | Seyda Neen median ms | Seyda Neen p95 ms |
|---|---:|---:|---:|---:|
| Reference 1 | 3.03 | 5.73 | 4.98 | 8.99 |
| Phase 1 run 1 | 3.17 | 5.73 | 4.66 | 8.66 |
| Phase 1 run 2 | 3.40 | 6.31 | 4.87 | 8.66 |
| Reference 2 | 3.15 | 5.43 | 4.72 | 8.63 |

Camera framing, visible static geometry, texture placement and illumination looked consistent in the paired previews. The exterior intervals overlap. The mean of the two interior run medians was 3.29 ms versus 3.09 ms, a difference of about 0.19 ms using unrounded values. Recheck the indoor scene over longer runs before concluding that performance is unchanged. Two runs per executable cannot isolate a cause or predict VSG performance.

The Windows client, editor, dedicated server and collision object tool built. All 21 tests in the active CTest preset passed. The separate Oblivion title integration test passed with the local Steam install. No TES4 world session, Vulkan device or VSG renderer was started.
