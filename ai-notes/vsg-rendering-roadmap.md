# VulkanSceneGraph renderer migration

This is the continuation plan for [rendering phase 1](vsg-rendering-phase-1.md). The OpenGL reference is the [Imperial Prison opening](oblivion-imperial-prison.md) through stage 20 at `73b709f7a1`. Preserve it as a playable, selectable reference until the last migration gate. Use the same assets, settings, camera transforms, world snapshots and lighting for comparisons. Keep measurements and captures in `ai-tests/`.

## Phase 9 cutover review

**Decision — keep OpenGL as the default.** The packaged Windows client plays both games with Vulkan. Frame intervals, outdoor appearance and memory use still differ materially. Linux, macOS and additional GPU families have no results from this run. Do not retire the GL compatibility context while VSG still consumes its output.

### Selecting the renderer

The [launcher Graphics page](../apps/launcher/graphicspage.cpp) offers **OpenGL** and **Vulkan (experimental)** in builds with the VSG client. An untouched profile inherits the client default. A saved `renderer=vsg` still works. The launcher writes `renderer=vulkan` or `renderer=opengl` when the choice changes. The command line takes precedence for that launch. Use `--renderer=opengl` for temporary recovery. A build without VSG can also reset an unsupported selection to OpenGL.

### Windows comparison

RelWithDebInfo, Windows 11, RTX 3080, 1280 × 720, uncapped. Each cell in the table is the average of two independent runs of 300 measured intervals after warmup. Both backends ran from the same local CMake install. The second repetition reversed the launch order. The fixture used seed 42, identical camera transforms and clear weather outdoors. See phase 8 for the effects settings. Startup is the time from process launch to the WorldEntered marker. Memory is peak sampled process working set, excluding dedicated GPU memory.

| Scene | Settings | Renderer | Median / p95 / p99 (ms) | CPU (ms) | GPU (ms) | Startup (s) | Peak (MiB) |
| --- | --- | --- | ---: | ---: | ---: | ---: | ---: |
| Guild | Default | OpenGL | 2.93 / 3.92 / 4.50 | 5.49 | 0.79 | 3.77 | 872 |
| Guild | Default | Vulkan | 3.64 / 5.39 / 6.29 | 5.68 | 0.28 | 3.61 | 1038 |
| Guild | Effects | OpenGL | 2.55 / 3.20 / 3.44 | 4.24 | 1.04 | 3.48 | 884 |
| Guild | Effects | Vulkan | 2.89 / 3.59 / 3.96 | 3.44 | 0.37 | 3.66 | 1052 |
| Seyda Neen | Default | OpenGL | 4.04 / 8.31 / 9.42 | 13.26 | 1.83 | 4.76 | 1133 |
| Seyda Neen | Default | Vulkan | 6.29 / 10.65 / 12.02 | 15.16 | 1.18 | 5.00 | 1600 |
| Seyda Neen | Effects | OpenGL | 5.51 / 9.45 / 11.52 | 18.57 | 3.50 | 4.73 | 1138 |
| Seyda Neen | Effects | Vulkan | 6.59 / 9.95 / 10.46 | 16.54 | 1.62 | 4.93 | 1599 |

CPU values sum process time across threads per measured frame, including the embedded server. Parallel work can exceed elapsed frame time. The OpenGL number uses OSG camera GPU queries over a late 120-sample window before the save. VSG uses the last 120-frame timestamp report. Their scopes differ, particularly for transfers, compatibility drawing and presentation. Lower GPU timestamps alone cannot establish a frame time advantage. None of the 4,800 sampled intervals exceeded 16.67 ms. Loading, shader compilation on cell changes and saving lie outside those intervals.

The JPEG comparison places OpenGL, Vulkan and the absolute per-channel difference side by side. The guild has similar geometry with differences in illumination. Seyda Neen shows brighter sky, different distant fog, terrain shadows and water materials. Mean absolute RGB error was about 2–3 levels of 255 in the guild and 11–16 outside. These figures include JPEG compression, moving actors and animation phase. Check full-resolution motion before accepting a visual match.

### Compatibility and packaging

- The installed Vulkan client completed the Imperial Prison opening to stage 20, saved and restored. An OpenGL host and Vulkan guest, then a Vulkan host and OpenGL guest, completed the two-client session fixture. It checks joining, leaving and rejoining. The Vulkan host also checks native actor attachments across both cycles.
- Morrowind saved and restored explored map data across both renderer changes. The same user directory and SQLite snapshot were used across each restart. The resume command overrides the profile's renderer.
- The Windows local install includes the launcher, embedded VSG shaders, VSG notices and a standalone server. The server install now uses the existing CMake runtime dependency set on non-Apple desktop builds. The launcher does not link VSG. An offscreen Qt check exercised a fresh profile, Vulkan selection, reloading the alias and returning to OpenGL. A second check compiled the graphics page without VSG and verified recovery from a Vulkan profile. The install smoke test ran the server help command and the packaged client window tests. All 22 CTest cases passed.
- Both renderers completed the three-lap exterior fixture with 14 moves, rain and an interior visit. VSG produced 37 distinct views and reached 110 terrain chunks. Sampled peak working set reached 3289 MiB on Vulkan and 1929 MiB on OpenGL. The travel test ran separately from the frame comparison and overlapped build work. Repeat this run under controlled memory pressure before treating the difference as a stable budget.

### Requirements before changing the default

1. Trace host memory for the same travel sequence across longer sessions. Separate page allocations, staging and retained GL resources, and profile compile stalls at scene transitions.
2. Compare outdoor fog and sky, animated water with the shader off, reflections, terrain shading and shadow coverage in motion. Include first-person weapons, night, underwater views, arbitrary post chains and map targets that still depend on GL. Keep the OpenGL fallback until those consumers have replacements.
3. Repeat the packaged runs on additional GPUs, Linux and macOS. Check validation layer output, unsupported devices, mixed DPI, accessibility and the distribution-specific packaging paths in the phase 8 checklist. A successful local install on this development machine only covers Windows. Confirm the default and explicit recovery paths in each package.

### Reproducing the checks

Run from the repository root with `$tes3` and `$tes4` set to the two games' data directories. The comparison script uses Python with Pillow and psutil. Neither is a runtime dependency. It produces `comparison.json`, process samples summarized in `process.json`, raw client logs, save previews and comparison strips under `ai-tests/`. Run benchmarks separately from other workloads.

```powershell
cmake --preset msvc2026-x64
cmake --build --preset relwithdebinfo
ctest --preset relwithdebinfo
cmake --install build/msvc2026-x64 --config RelWithDebInfo --prefix "$PWD/ai-tests/vsg/desktop"
$client = "$PWD/ai-tests/vsg/desktop/numidium.exe"
python -B scripts/test_vsg_window.py --numidium $client --local-install
python -B scripts/test_renderer_comparison.py --numidium $client --data $tes3 --repeats 2
python -B scripts/test_renderer_sessions.py --numidium $client --morrowind $tes3 --oblivion $tes4
python -B scripts/test_oblivion_opening.py --numidium $client --data $tes4 --renderer vulkan
python -B scripts/test_vsg_exteriors.py --numidium $client --data $tes3 --renderer vulkan --cycles 3
python -B scripts/test_vsg_exteriors.py --numidium $client --data $tes3 --renderer opengl --cycles 3
```

## Phase 8.5 performance and frame ownership

OpenGL remains the default. VSG now presents from the [client frame loop](../apps/numidium/engine.cpp) after the compatibility traversal. The hidden SDL OpenGL window never swaps. A native world frame omits the OpenGL scene and its shadow cameras, and skips the OpenGL post-processing canvas. The UI, offscreen cameras and save readback still run. Menus, loading screens and video can draw UI batches over black without importing a full framebuffer. The startup splash and scenes that request a legacy background keep the import path.

- [Terrain selection](../components/terrain/quadtreeworld.cpp) shares one LOD and stitching implementation between explicit page requests and camera traversal. The native view supplies the eye and reference time directly. Intersection, map and legacy cameras still use their own visitors.
- [Actor processing](../apps/numidium/mwrender/vsgactors.cpp) advances NIF particle processors and updaters during the existing pose extraction walk when the main OpenGL world is absent. The compatibility path keeps its own simulation clock. Unchanged bone palettes, morphed positions and animated materials no longer request fresh transfers. Skeleton controllers, particle simulation and scene extraction still use OSG objects.
- [View masks](../apps/numidium/mwrender/vsgviews.hpp) select separate indirect command and transform ranges. The eye uses hierarchical depth when enabled. The mirror and light compact against their own frusta without the eye's occlusion data. The shadow target has no color attachment. Cutouts retain the material alpha test, and each terrain mesh writes depth once across all of its material layers.
- [Frame submission](../apps/numidium/mwrender/vsgframe.cpp) records uploads and visibility, reflection and shadow commands on persistent workers while the calling thread records the world and UI. Empty auxiliary graphs do no work. Each graph owns its traversal and command pool. One graphics queue executes the buffers in dependency order. Compilation, resizing and scene replacement still drain in-flight slots.

### Verification

Run the [baseline](../scripts/test_render_baseline.py) with each renderer, with and without `--effects`. Use `--no-frame-capture` during measurement so a Vulkan swapchain capture cannot stall one of the sampled frames. This option retains the save preview check after the timing interval. For Vulkan, `--visibility hierarchical` checks indirect drawing and reports the final 120-frame timing window. Set `NUMIDIUM_VSG_SERIAL_VIEWS=1` to record the same extra views on the main thread for comparison. Remove it for parallel runs. `NUMIDIUM_VSG_LEGACY_LAYER=1` forces background import for diagnosis. Leave it unset for native timings.

The effects, exterior, actor and moving-object fixtures set `NUMIDIUM_VSG_CAPTURE_WORLD_ONLY=1` with `NUMIDIUM_VSG_CAPTURE_FRAMES` to count presented world views. The menu fixture still counts every presentation, including intro movies. A global frame number can otherwise land on an arbitrarily fast loading screen.

### Phase 8.5 measurements

Windows, RTX 3080, RelWithDebInfo, 1280 × 720, 300 uncapped intervals per case. Figures are median / p95 in milliseconds. The phase 8 column uses the additional matched-settings run before this work, separate from the earlier phase 8 table below. The two right-hand columns use the same current build, preset and test content with `--no-frame-capture`. The effects setting requests refraction, detail 4 reflections at 512, 1024 shadows, bloomlinear and adjustments. The backends still differ in lighting, shadow coverage and post implementations.

| Scene | Settings | Phase 8 VSG | Phase 8.5 VSG | OpenGL |
| --- | --- | ---: | ---: | ---: |
| Guild of Mages | Default | 3.69 / 4.70 | 2.79 / 3.50 | 2.88 / 4.17 |
| Guild of Mages | Effects | 5.54 / 6.37 | 2.97 / 4.49 | 2.48 / 3.21 |
| Seyda Neen | Default | 6.06 / 9.38 | 5.41 / 8.89 | 3.80 / 8.13 |
| Seyda Neen | Effects | 12.10 / 15.10 | 6.23 / 9.58 | 5.44 / 8.82 |

The final 120-frame Seyda Neen effects window averaged 1.27 ms recording and submitting commands, versus 2.54 ms with serial view recording. GPU timestamps averaged 1.88 ms in the parallel run. GPU and CPU work overlap. The interval also includes simulation, animation and compatibility work. Daylight remained slower than OpenGL, and the small default guild difference is within run-to-run variation. Repeat over longer sessions before drawing conclusions about tail latency.

The full preset and all 22 CTest cases passed. Live checks covered both games' UI, save and resume, prison travel, visibility changes, actor rendering, Jolt overlay, static inspection, window selection and resizing. The outdoor check completed six moves with 18 distinct views, 110 chunks at peak, live rain particles and a peak process working set of 3056 MiB. Forcing the compatibility layer confirmed depth import at 1280 × 720 in both effects scenes. Its medians were 9.73 ms in the guild and 14.76 ms outdoors. Those figures include legacy rendering as well as readback. Neither native run imported legacy depth.

See phase 8 for the game data fixtures and phase 7.5 for profiling details. Phase 9 still requires visual parity, sustained measurements, other hardware and multiplayer coverage.

## Phase 8 implementation and cutover gates

OpenGL remains the default. Phase 8 adds the VSG effects path and playtest controls. Phase 8.5 above revises the execution and visibility of these passes. Keep the default unchanged until the visual, performance and platform checks below pass. Earlier measurements in this file describe the corresponding phase.

### Render passes

[VsgEffects](../apps/numidium/mwrender/vsgeffects.cpp) builds auxiliary views on the existing graphics queue. The ordinary direct path stays available when no effect needs scene color or depth. The other path draws optional reflection and shadow views, renders the world into a color and reversed-depth target, then [composites](../apps/numidium/mwrender/shaders/composite.frag) into the swapchain before debug overlays and the HUD. Size and pass changes rebuild the targets. Camera and effect parameters update in place.

- Exterior water reuses the six moving wave bands, contact positions from the simulation, rain intensity and the actual water level. Enabling the water shader allows a clipped mirror view and depth-aware refraction. Water and terrain use the same projection. The OpenGL reflection and ripple targets are disabled while the exterior presenter owns the surface.
- Shadows use one texel-aligned directional depth map with filtered sampling and a distance fade. Objects, terrain, actors and the third-person player have separate caster switches. The indirect draw list admits objects in the main view, reflected view or shadow footprint. The shadow comparison uses the visible receiver depth after opaque drawing.
- [VsgActors](../apps/numidium/mwrender/vsgactors.cpp) consumes existing CPU particle state, fixed axes or billboard orientation, color, size, rotation and texture tiles. Sprites use instanced draws, alpha or additive blending and depth testing. Weather follows the camera. Actor attachments, temporary world effects and Luau scene models share the material and animation path. Projectiles can contribute point lights. The server and the Luau v2 API are unchanged.
- The stock adjustments, bloomlinear and debug depth settings feed the composite shader. Unknown technique names produce a warning. World-save previews omit HUD batches. Normal screenshots wait in order for a frame with the UI. The capture paths read the presented RGB surface.

### Playtesting and verification

With VSG enabled at configure time, **Rendering → Playtest Renderer** in the editor can select Client default, OpenGL or Vulkan. The editor passes the explicit choice to its child process alongside the existing content and startup script. The default leaves the renderer argument unset. The editor viewport still uses Qt and OSG. No tool gains a Vulkan link requirement. The static inspection viewer below still targets mesh inspection, independent of the live world passes.

Run these checks from the repository root with the existing client and data paths. The effects fixture uses a 512-pixel reflection target, 1024-pixel shadow map, refraction, bloom and adjustments. It checks creation and removal of a lit Luau projectile and a separate impact, the opaque frame readback, saved JPEGs and 300 intervals per scene. The travel fixture checks live particles during the rain transition.

```powershell
python -B scripts/test_render_baseline.py --numidium $client --data $tes3 --renderer vulkan --effects
python -B scripts/test_render_baseline.py --numidium $client --data $tes3 --renderer vulkan
python -B scripts/test_vsg_exteriors.py --numidium $client --data $tes3 --renderer vulkan --cycles 1
python -B scripts/test_vsg_ui.py --numidium $client --morrowind $tes3 --oblivion $tes4
python -B scripts/test_vsg_window.py --numidium $client
python -B scripts/test_vsg_interiors.py --numidium $client --morrowind $tes3 --oblivion $tes4
```

### Phase 8 measurements

Windows, RTX 3080, RelWithDebInfo at 1280 × 720. Each cell below reports median and 95th percentile frame intervals in milliseconds over 300 frames. These are client intervals and include work outside the GPU. The control uses default VSG settings, including the water surface in Seyda Neen. The additional settings are enabled together, so this comparison does not isolate any one pass.

| Scene | Default OpenGL | Default VSG | VSG effects fixture |
| --- | ---: | ---: | ---: |
| Balmora, Guild of Mages | 2.13 / 3.35 | 3.69 / 4.70 | 6.51 / 8.18 |
| Seyda Neen | 3.86 / 7.22 | 5.95 / 9.34 | 12.57 / 13.97 |

The one-cycle travel check made six moves, reached 110 terrain chunks and peaked at 3345 MiB resident. The rain view exceeded 1000 active particles. Profile the auxiliary views, full-resolution bloom taps, legacy rendering and recompilation during emitter growth separately before drawing conclusions about performance. Keep the long-session and hardware comparison gates for phase 9.

The full preset built the client, server, editor and utilities. All 22 configured CTest cases passed. Desktop checks covered the Oblivion intro and title, prison and travel, Morrowind save and resume, pause, scaled preview and equipment. The window and static inspection tests passed for both games. The rebuilt niftest read the frost projectile and impact from Morrowind.bsa and an Imperial head part from the Oblivion meshes archive. These checks run independently of the editor's own viewport.

### Remaining dependencies and parity checks

| Area | Current dependency or difference | Check before cutover |
| --- | --- | --- |
| World and resources | OSG still supplies NIF updates and controllers, particle simulation, picking, some bounds, terrain page nodes, image decoding and compatibility cameras. | Verify simulation timing and animation after extracting each dependency. Test particle occlusion under roofs, trails, sorted transparency, glow and distortion spells. |
| Auxiliary rendering | Legacy color and depth can still supply the night sky, underwater scenes, first-person weapon projection and unsupported cells. Legacy shadow and post work can still overlap VSG on frames that import the background. | Profile cold loads, travel and topology changes. Compare reflected lighting, transparent surfaces, grazing angles and shadow bias against OpenGL. Split shadow maps, all reflection detail masks and arbitrary modded .nfx programs remain open. |
| UI and tools | The client still requires a working OpenGL context for the compatibility layer and some map, video and preview resources. Screenshot encoders use osgDB. The editor embeds osgQt. | Check F12 encoders and simultaneous save requests, exercise a real editor launch and inspect both editor viewports. Keep command-line tools and the server buildable without VSG. |
| Accessibility and platforms | Windows desktop captures cover the existing scaled and clipped UI fixture. High contrast, screen magnification, controller-only navigation, screen readers, HDR, mixed-DPI moves and device loss need manual checks. | Recheck focus and text contrast with post effects enabled. Verify Linux, macOS portability, other GPUs, depth format support, packaging and validation layers before changing defaults. |

### Phase 7.5 performance work

[Frame scheduling](../apps/numidium/mwrender/vsgframe.cpp) uses two in-flight slots with independent UI staging buffers, descriptor lifetimes and timestamp ranges. The worker performs VSG early transfers, prepares dirty placement ranges and records the upload and visibility command graph. The render thread records the preview, world and HUD graph concurrently. Both are submitted in order on one graphics queue. Captures wait for their own submission. Resize and changes to compiled scene resources drain the slots. Shutdown still waits for the device. No asynchronous file streaming or dedicated copy queue is assumed.

The viewer, command graphs and UI pipelines persist. Grid changes retain mesh and material state for models still in use. They rebuild placement lists, including the indirect batch directory. Unchanged frames update only moved, hidden or newly enabled opaque placements. Static mesh and texture sources can be released after staging. Live morph, skin and light data remain available. New scene topology can still cause a synchronous compile and upload spike.

[Visibility](../apps/numidium/mwrender/vsgvisibility.cpp) batches opaque local mesh instances by geometry and material. A [compute shader](../apps/numidium/mwrender/shaders/visibility.comp) builds current-frame reversed-Z coverage from a bounded subset of large solid triangles. Only fully covered cells count. Four levels from 128 by 64 down to 16 by 8 let the shader reject hidden bounding spheres without using last frame's depth, reading a depth buffer on the CPU or trusting alpha-tested occluders. It compacts visible transforms and writes indexed indirect commands. This is a conservative approximation. It can miss opportunities to cull, especially near the camera. Blended shapes retain their individual sorting. Actors, terrain and distant pages still use VSG traversal. Queues without compute and the standalone inspection viewer use direct draws.

Set the client and Morrowind data paths as shown in the exterior checks below. Each visibility mode collects a fresh set of 300 intervals and checks the requested path. The resulting `timings.json` includes the last 120-frame presentation window. The GPU total includes visibility, uploads recorded in the first graph and graphics work. Separate VSG transfer submissions, engine simulation and legacy traversal are outside that GPU interval. A GPU value of -1 means no usable timestamp results.

```powershell
foreach ($mode in 'direct', 'frustum', 'hierarchical') {
    python -B scripts/test_render_baseline.py --numidium $client --data $tes3 --renderer vulkan --visibility $mode
}
```

For ordinary client runs, set `NUMIDIUM_VSG_PROFILE=1` for timings, `NUMIDIUM_VSG_DIRECT=1` for direct submission, `NUMIDIUM_VSG_NO_OCCLUSION=1` for frustum-only compute, or `NUMIDIUM_VSG_LEGACY_LAYER=1` to force the compatibility background in WorldScene. Clear these environment variables to restore defaults.

### Phase 7.5 measurements

One Windows RTX 3080 sample per renderer and scene at 1280 by 720, with 300 measured frame intervals. The table reports median and 95th percentile in milliseconds. These are client frame times, including simulation. Retain OpenGL as the default while exterior frame time and feature parity remain open.

| Scene | Phase 7 Vulkan | Phase 7.5 Vulkan | OpenGL rerun |
| --- | --- | --- | --- |
| Seyda Neen | 17.79 / 21.86 | 5.98 / 9.38 | 3.83 / 7.35 |
| Balmora Guild of Mages | 8.23 / 10.85 | 3.03 / 3.77 | 3.01 / 5.27 |

In the last presentation window at Seyda Neen the GPU interval averaged 1.05 ms, including 0.43 ms of preparation. CPU scene processing averaged 0.54 ms and recording plus submission 0.79 ms. The corresponding guild times were 0.23, 0.08, 0.21 and 0.22 ms. CPU and GPU times overlap. The outdoor run grouped 3,045 opaque mesh placements into 513 indirect commands. The guild grouped 855 into 321. These counts are for the converted models only. Most of the end-to-end improvement appeared after removing the full-frame background copies. The tests do not establish an independent speedup for hierarchical occlusion.

Six laps of the travel test completed 26 server moves, 31 terrain updates, a peak of 110 chunks and 43 distinct captures. Peak working set was 3,476 MiB, down 132 MiB from phase 7. Dedicated GPU memory is outside this measurement. Continue profiling the retained compatibility traversal, asset duplication, page compilation and frame spikes before cutover.

The standard OpenGL profile uses animated water textures. For the optional OpenGL shader comparison, add `--scene seyda --shader-water` to the OpenGL baseline command. The shader-enabled sample measured 4.76 / 9.43 ms. It reflects the opposite bank and trees. The VSG surface currently reflects the sky approximation, so it looks brighter. VSG uses its shader for both settings.

### Exteriors

[WorldScene](../apps/numidium/mwrender/worldscene.cpp) follows the active grid. The [quadtree](../components/terrain/quadtreeworld.cpp) sends the main camera's selection to the [Vulkan exterior pass](../apps/numidium/mwrender/vsgexterior.cpp). Auxiliary cameras and picking retain their own traversal. Both backends share the height samples, normals, colors, stitched indices and placement selection. Caching by geometry preserves terrain uploads when the pager replaces a transform. Grid changes rebuild local placement batches and keep the camera, actors and page cache.

[Terrain shading](../apps/numidium/mwrender/shaders/terrain.frag) uses VFS diffuse maps and the storage provider's blend maps. Large meshes retain their LOD with cell-sized material regions. The [geometry adapter](../apps/numidium/mwrender/vsgactors.cpp) handles paged meshes, facing billboards and instanced groundcover. Frustum bounds apply to static shapes and page geometry. The stock test covers trees and other vegetation. Dedicated groundcover plugins, modded normal maps and TES4 exterior cells need separate comparisons.

Luau determines weather. [The sky adapter](../apps/numidium/mwrender/sky.cpp) supplies cloud textures, orientation, scrolling and transitions. [The atmosphere shader](../apps/numidium/mwrender/shaders/atmosphere.frag) shades the daylight sky, sun and clouds and intersects view rays with the water plane using reversed depth. Water samples the same six moving bands of `textures/numidium/water_nm.png` as [OpenGL](../files/shaders/compatibility/water.frag). Rain changes the wave strengths. The reflected sky is approximate. Scene reflections, refraction, contact ripples, the full atmosphere, stars, moons and particle effects remain for phase 8. Ordinary daylight and guild scenes skip color and depth import. The legacy background is still needed for night, precipitation, underwater views, drawn first-person weapons, unsupported scenes and some UI targets. The offscreen OpenGL context, animation adapters and auxiliary traversals are still present.

Use [the baseline](../scripts/test_render_baseline.py) for clear-weather views, frame intervals and save previews. [The travel check](../scripts/test_vsg_exteriors.py) uses a 20,000-unit view distance, active-grid object paging and a weather transition. It moves the server player through four neighboring exterior cells, enters the Balmora Guild of Mages and returns to Seyda Neen. It checks client positions, renderer transitions, page reuse and nonblank Vulkan captures. Disposable profiles include a resident-memory trace on Windows or Linux. These are repeated cell-entry tests. Walking, flight and long multiplayer sessions need more profiling before cutover.

```powershell
$client = 'build/msvc2026-x64/RelWithDebInfo/numidium.exe'
$tes3 = 'C:/Steam/steamapps/common/Morrowind/Data Files'
foreach ($renderer in 'opengl', 'vulkan') {
    python -B scripts/test_render_baseline.py --numidium $client --data $tes3 --renderer $renderer
    python -B scripts/test_vsg_exteriors.py --numidium $client --data $tes3 --renderer $renderer --cycles 6
}
```

The phase 7 reference at 1280x720 in clear weather on Windows used 300 frames per scene. These local observations include compatibility overhead.

| Scene | OpenGL median / p95 | Vulkan median / p95 |
| --- | --- | --- |
| Seyda Neen | 4.01 / 8.46 ms | 17.79 / 21.86 ms |
| Balmora Guild of Mages | 2.35 / 4.35 ms | 8.23 / 10.85 ms |

The stock baseline selected 84 terrain chunks and 1,676 local instances. Distant terrain selected 110 chunks and retained 20 on typical cell changes. Both backends completed 26 server moves over six laps, including the guild visit and return. The Vulkan test observed 28 distinct captures. Peak process working set was 3,608 MiB on Vulkan and 2,037 MiB on OpenGL. Vulkan lap peaks were 3,417, 3,531, 3,418, 3,522, 3,608 and 3,566 MiB. This sample includes the existing OpenGL path and excludes dedicated GPU memory. It does not establish long-term stability. Profile page conversion, synchronous graph compilation, transfers, draw counts and the frame fence before switching defaults.

### Actors and previews

[Shared actor data](../components/render/actor.hpp) describes joints, attachments, inverse binds and influence groups using CPU math types. [NIF animation](../components/nif/animation.cpp) provides transform track evaluation and compressed cubic KF sampling. Both renderers consume the same poses. [Skin import](../components/nif/renderdata.cpp) reads the full list of bone weights. OpenGL evaluates the palette on the CPU. [The Vulkan vertex shader](../apps/numidium/mwrender/shaders/actor.vert) uses a per-vertex range into a storage buffer and the live joint matrices. It preserves more than four weights and passes rigid vertices through unchanged.

[The actor adapter](../apps/numidium/mwrender/vsgactors.cpp) reads active parts from the existing animation and equipment graph after updates. Each path gets an independent pose. The main camera skips converted actors, while auxiliary cameras and intersection tests retain the original geometry. The client recompiles when parts appear or disappear. Pose-only changes update buffers. The replicated interior no longer needs the OpenGL actor color or depth readback. The Morrowind interior path handles NPCs, creatures and the third-person player. First-person arms keep the existing separate projection. [Vulkan previews](../apps/numidium/mwrender/vsgpreviews.cpp) render to sampled images before UI composition. The old preview camera is still maintained for picking. The player inventory, maps and scripting interfaces are unchanged.

[Oblivion's Luau policy](../files/data/scripts/numidium-v2/oblivion/actors.lua) chooses the skeleton, clips, outfit parts, attachment joint, texture fallbacks and EGM sidecars. The content catalog exposes the optional SymmetricShapeWeights and AsymmetricShapeWeights arrays on ActorRecord. [EGM evaluation](../components/nif/egm.cpp) applies the NPC's signed offsets to an instance-local mesh before skinning. A larger basis requires a matching TRI neutral mesh and appended vertex count. The stock human head has 1,275 neutral vertices and 461 additional expression vertices. The ears have 742 vertices. Mismatched assets leave the neutral geometry intact. The renderer does not change the simulation, protocol or saved appearance.

This starts FaceGen geometry support for the current prison outfits. Race and sex specific models and coefficients, EGT complexion textures, hair color, normal regeneration, expressions, lip sync and character editing remain separate follow-up work. The stock cast still uses the body and face assets chosen by Luau. Lighting, translucent materials and hair can differ from OpenGL. OSG animation nodes, CPU math, auxiliary passes, maps and parts of the sky still require the existing dependencies. Do not remove OpenGL yet.

Run these checks from the repository root in addition to the opening, multiplayer, baseline and UI checks below.

```powershell
$client = 'build/msvc2026-x64/RelWithDebInfo/numidium.exe'
$tes4 = 'C:/Steam/steamapps/common/Oblivion/Data'
python -B scripts/test_vsg_actors.py --numidium $client --oblivion $tes4
$check = (Resolve-Path 'build/msvc2026-x64/RelWithDebInfo/numidium-esmloader-test.exe').Path
New-Item -ItemType Directory -Force ai-tests/vsg | Out-Null
Push-Location ai-tests/vsg
try { & $check "$tes4/Oblivion.esm" } finally { Pop-Location }
```

The actor fixture relocates the Emperor, hides him and restores him. It checks the captured pixels, the skinned and rigid part counts, and the absence of the legacy actor readback. The Windows run went from 38 skins and 19 rigid parts to 33 and 15, then back to 38 and 19. The guild produced 88 skinned, 46 rigid and seven morphing pieces. The 512Ã—1024 inventory preview test checked the visible figure and 125% clipping. The equipment test exercised pickup, slot selection and changes to equipped parts. The stock-data executable also checks joint ordering, looped idle and walk clips, neutral head correspondence and the character record weights.

### Live interiors

Select `--renderer=vulkan` and use the ordinary game flow. [InteriorScene](../apps/numidium/mwrender/interiorscene.cpp) forwards placement IDs, enable state, interpolated transforms and rigid part poses from the existing client replica to the [VSG scene](../apps/numidium/mwrender/vsgscene.cpp). The world owns the active layer. Changing cells or restoring a save replaces it. The viewer and client share model conversion and shaders. Each instance has independent visibility and pose state. Each moving shape follows its closest driven NIF ancestor and retains its local offset. The server, Jolt simulation, saves, Luau rules and protocol remain unchanged.

For Morrowind, [WorldScene](../apps/numidium/mwrender/worldscene.cpp) tracks compatible NIF objects in interior and exterior cells, including moves, scale changes, removals and dropped items. It assigns local render IDs and suppresses the original meshes only in the main camera, preserving map views and picking. Adding objects or transferring them between cells can rebuild the layer. Animated props and light fixtures use the actor adapter. Quasi-exteriors retain the original renderer. Save thumbnails capture the composed scene before the HUD.

Desktop OpenGL is still required for the hidden compatibility drawable. The [presenter](../apps/numidium/mwrender/vsgui.cpp) imports color and depth on request for remaining legacy world effects. It draws the live Vulkan scene, then overlays optional Jolt edges and the Luau UI. Maps and some other UI targets still use texture transfers. Frame slots protect their own staging memory. Phase 8 should reduce the remaining transfers and auxiliary rendering cost.

The following checks use isolated profiles under `ai-tests/`. The [visibility check](../scripts/test_vsg_dynamic.py) uses a temporary server script to disable and restore the bones under the prison window. It checks the actual model pixels independently of collision lines. Set `NUMIDIUM_DEBUG_COLLISION=1` to inspect the replicated collision shapes manually.

```powershell
$client = 'build/msvc2026-x64/RelWithDebInfo/numidium.exe'
$tes4 = 'C:/Steam/steamapps/common/Oblivion/Data'
$tes3 = 'C:/Steam/steamapps/common/Morrowind/Data Files'
python -B scripts/test_vsg_dynamic.py --numidium $client --oblivion $tes4
python -B scripts/test_oblivion_opening.py --numidium $client --data $tes4 --renderer vulkan
python -B scripts/test_oblivion_sessions.py --numidium $client --data $tes4 --renderer vulkan
python -B scripts/test_render_baseline.py --numidium $client --data $tes3 --renderer vulkan
```

The Windows checks covered the prison opening through stage 20 and reload, private saves, a host and guest, and round-trip travel between ImperialDungeon01 and ImperialDungeon02. The stock hanging chain bound 28 shapes to 28 poses and the moving wall bound two shapes to two poses. The visibility probe measured 2,855, 1,950 and 2,855 wireframe pixels, with 1,408 separate model pixels changing and returning. The Morrowind baseline covered the Balmora guild interior, its HUD-free save image and the Seyda Neen exterior. Use the UI regression below to check live scene selection during pause, travel and inventory use.

### Client UI

With a configured game profile, run `numidium.exe --renderer=vulkan` or set `renderer=vulkan` in numidium.cfg. Use the ordinary Luau startup and in-game flows. The SDL window owns Vulkan presentation, input and native cursors. [The UI backend](../apps/numidium/mwrender/vsgui.cpp) draws the ordered, clipped triangles from the [existing layout and batch path](../components/myguiplatform/uipresenter.hpp) with Vulkan pipelines. Textures, font atlases and decoded video frames upload from CPU memory. The shared Luau text layout accounts for TrueType atlas supersampling at non-unit GUI scales. Game scripts, save formats and network messages are unchanged.

Run the [desktop UI regression](../scripts/test_vsg_ui.py) with the installed game data. It uses disposable profiles, runs the existing Luau scenarios, and checks Vulkan captures, including a clipped overlay and a live character preview at 125% GUI scale. Use `--case preview` for just the latter, or `--case equipment` to exercise picking, equipping and removing items, tooltips and map views. The `NUMIDIUM_VSG_CAPTURE_FRAMES` diagnostic takes comma-separated frame numbers and saves opaque BMPs under the profile's screenshots directory. The static viewer also discards attachment alpha on export so translucent effects do not create holes in screenshots.

```powershell
python -B scripts/test_vsg_ui.py --numidium build/msvc2026-x64/RelWithDebInfo/numidium.exe --oblivion 'C:/Steam/steamapps/common/Oblivion/Data' --morrowind 'C:/Steam/steamapps/common/Morrowind/Data Files'
```

Local Windows checks covered both title flows, video frames, the prison HUD, pause and travel, and the Morrowind loading panel, subtitles, save/resume and inventory. The scaled preview probe at 800Ã—600 drew a 30Ã—20 pixel rectangle from a 24Ã—16 logical clipping region and used a 512Ã—1024 character texture. The bright magenta rectangle only exists in this fixture. A separate client check minimized and restored the window, resized it during the Bethesda intro and used Escape to advance to the 2K video. Physical gamepad input remains a manual check.

### Static viewer

Select a profile with the matching master, data paths and fallback archives. From the build output directory run one of these commands.

```powershell
.\numidium.exe --renderer=vulkan --start ImperialDungeon01
.\numidium.exe --renderer=vulkan --start "Balmora, Guild of Mages" --vsg-camera=-466.951820,-337.685780,-124.004655,0,0,60
```

The camera override accepts eye X, Y, Z in world units, yaw and pitch in radians and vertical FOV in degrees. The viewer uses the session's Luau presentation settings, camera callback and starting marker where available. Other cells use a provisional entry pose. Use the override to reproduce a specific viewpoint. Arrow keys turn, WASD moves, E rises, Q descends and Escape exits. These inspection controls have no collision. Use `--vsg-smoke-test` without a cell for the phase 2 window check. With `--skip-menu`, a start cell belongs to normal gameplay unless an explicit preview camera or smoke test is requested. Use `--renderer=opengl` to override a Vulkan configuration.

The [static cell description](../components/esmloader/staticinterior.cpp) keeps model placement independent of collision. The [VSG viewer](../apps/numidium/mwrender/vsgscene.cpp) consumes the shared camera, NIF mesh, material and light descriptions. [Model conversion](../apps/numidium/mwrender/vsgmodels.cpp) shares placed models, traverses inherited NIF state, filters editor and collision geometry, indexes triangle lists and strips, selects UV sets and handles depth, cutouts and alpha blending. [Texture upload](../apps/numidium/mwrender/vsgtextures.cpp) copies pixels into owned storage, including BC1/2/3 mip chains. The renderer still uses the existing CPU image decoders and some OSG math types. The interior shaders handle diffuse, normal and glow maps, ambient and directional light, fog and up to 128 active point lights.

## Build and checks

The [VSG recipe](../extern/vsg.cmake) fetches a hash-checked 1.1.15 archive, preferring `deps/sources/VulkanSceneGraph-1.1.15.tar.gz` when available. CMake builds a static client dependency. SDL3 supplies platform extensions and the surface. VSG's native window system and runtime GLSL compiler are disabled. CMake invokes glslangValidator or glslang to embed SPIR-V in the client. Keep GPU resources alive until work completes and destroy the Vulkan surface before the SDL window.

Use `cmake --preset msvc2026-x64` and `cmake --build --preset relwithdebinfo`. Other CMake configurations can enable the client path with `-DNUMIDIUM_ENABLE_VSG=ON` and an SDK discoverable by FindVulkan. The [Windows preset bootstrap](../extern/windows/Dependencies.cmake) uses the pinned vcpkg checkout to provision headers, the import library and the shader compiler in `deps/vulkan-vcpkg` if needed. Windows uses the system loader on demand. No Visual Studio project edits or copied driver DLLs are needed. Use `-DNUMIDIUM_ENABLE_VSG=OFF` for an OpenGL-only configuration. A server-only build skips VSG.

Run `python -B scripts/test_vsg_window.py --numidium build/msvc2026-x64/RelWithDebInfo/numidium.exe` on a Vulkan desktop. It checks invalid options, missing SDL Vulkan support, CLI and config selection, presentation, resize and exit. The stand-alone smoke command is `numidium --renderer=vulkan --vsg-smoke-test`. No game data is required. Keep display-dependent checks separate from headless CTest.

Local Windows verification on an RTX 3080 reported Vulkan 1.4 and three swapchain images. The smoke runs presented six frames across a 640Ã—480 to 800Ã—540 resize. An interactive check exercised minimize, restore, resize and Escape. A separate OpenGL-only configuration generated successfully with Vulkan discovery disabled.

Run the [interior comparison](../scripts/test_vsg_interiors.py) from the repository root with a Vulkan 1.1 device supporting BC compression. The test uses isolated profiles and reads a frame back directly from the swapchain before resizing. It checks scene statistics, light counts, pixel variation, presentation and clean exit. `--vsg-smoke-test` with a start cell writes `screenshots/vsg-interior.bmp` in the active user data directory.

```powershell
python -B scripts/test_vsg_interiors.py --numidium build/msvc2026-x64/RelWithDebInfo/numidium.exe --oblivion 'C:/Steam/steamapps/common/Oblivion/Data' --morrowind 'C:/Steam/steamapps/common/Morrowind/Data Files'
```

The prison comparison uses the OpenGL client log's eye (568, -54, 11), yaw 1.32921 and vertical FOV 65 degrees. The unmodified Luau start marker differs by less than one unit before simulation. The guild pose comes from `BASELINE_CAMERA` in [the Morrowind baseline](../scripts/test_render_baseline.py). Compare wall seams, window bars, bones and bunk in the prison, then the beams, wall hanging and candle table in the guild. Preview JPEG aspect or crop can differ from the full frame. The viewer has no actor, modal or HUD. Light flicker, particles, animated materials, simulation adjustments and final effects remain for subsequent phases. Differences in light intensity around the prison window and candle remain visible.

On the Windows preset with an RTX 3080, the stock prison produced 382 visible instances, 88,170 triangles across unique meshes, 222 texture entries and 19 active lights. The guild produced 300 instances, 25,554 unique triangles, 135 texture entries and 30 active lights. These are observations for the installed assets. The tests allow different counts.

For future VSG issues, the user suggested the [OpenMW clockwork-alpha branch](https://gitlab.com/OursCodeur/openmw/-/tree/clockwork-alpha?ref_type=heads) as an optional implementation reference. Phase 3 was developed and checked against the local VSG sources and Numidium's OpenGL renderer.

## Responsibility and scope

Luau v2 selects game-specific assets, animations, UI, appearance, camera rules and gameplay. The game-independent engine owns loading, sampling and describing geometry, actors, poses and cameras. Each renderer owns device resources, uploads, pipelines, GPU animation, culling and presentation. Keep scene graph objects out of public Luau interfaces, saves, simulation and the network protocol. No graphics context or VSG dependency belongs on the dedicated server. Preserve Jolt collision independence.

## Phases and exit criteria

1. **Shared data, complete.** The phase 1 notes cover mesh and material descriptions, lights, cameras, collision separation and Morrowind baselines.
2. **Device and window, complete.** Make VSG an optional client build dependency in repository CMake. Allow explicit runtime selection, exercise SDL window creation, surface, graphics and presentation queues, swapchain, clear pass, resize, minimized windows and teardown. Keep normal OpenGL play and server builds working. This is a presentation test with no game content.
3. **Static interiors, complete.** Consume the existing render descriptions from the VFS. Add owned upload lifetimes, transforms, indexed meshes, DDS textures, UVs, material states, depth, transparency and interior lights. Compare the Imperial Prison and Balmora Guild of Mages at matched camera poses. Keep scene loading independent of GUI startup.
4. **Client UI, complete.** Implement the existing Luau v2 draw interface, fonts, cursors, video textures, clipping, render targets and previews. Verify the intro, title, loading screen, HUD, scaling and pause menus for both games. Retain SDL input semantics.
5. **Dynamic scenes, complete.** Track placement identity, scene changes, enable state, animated doors, passage, chains, clutter and debug collision. Check travel, pause, save and reload against the same Jolt simulation.
6. **Actors, complete.** Move skeleton, skin weights, inverse bind data, animation sampling and attachment descriptions out of OSG-specific code. Match idle and walk clips, the prison escort, Morrowind animation, equipment and replicated actors in both backends. Begin FaceGen geometry on the shared actor and preview interfaces. Keep morph data and evaluation reusable across renderers.
7. **Exteriors, complete.** Compare terrain paging, distant objects, vegetation, weather, water and sky at Seyda Neen and across cell boundaries. Test sustained travel and memory usage.
7.5. **VSG performance, implemented.** Profile CPU and GPU work, overlap transfers and recording, reuse scene resources, reduce background readbacks, batch opaque draws, test frustum and hierarchical occlusion, and compare frame intervals and memory. Keep parity as a cutover gate.
8. **Effects and remaining features, implemented with parity checks outstanding.** See the render pass inventory and cutover gates above.
8.5. **Frame ownership and performance, implemented.** Skip redundant legacy work, select terrain directly, split visibility by view, specialize shadow drawing, record auxiliary passes concurrently and compare both backends.
9. **Cutover review, Windows checks complete and default switch deferred.** See the phase 9 evidence and requirements above. Preserve explicit renderer selection. Change the default only after platform, performance and visual parity.
10. **OpenGL retirement.** Replace the remaining client framebuffer imports, native UI targets and compatibility views before removing the hidden context. Preserve independently buildable tools and the headless server.
11. **OSG runtime retirement.** Move scene extraction, controllers, animation, particle simulation, picking and terrain ownership behind shared engine interfaces. Retain VSG for presentation and Luau v2 for game rules.
12. **GPU-driven rendering.** Profile more indirect batching, material and descriptor reuse, GPU animation and occlusion on the supported device set.
13. **Rendering concurrency.** Stream and compile resources asynchronously, snapshot simulation state and bound presentation latency. Test multiplayer and single-player input timing.
14. **Advanced graphics.** Compare improved lighting, shadows, water, temporal antialiasing and upscaling against the established baselines.

Gameplay work independent of rendering can continue alongside these phases. Do not introduce renderer-specific save, mod or network requirements.
