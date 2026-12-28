# VulkanSceneGraph renderer migration

This is the continuation plan for [rendering phase 1](vsg-rendering-phase-1.md). The OpenGL reference is the [Imperial Prison opening](oblivion-imperial-prison.md) through stage 20 at `73b709f7a1`. Preserve it as a playable, selectable reference until the last migration gate. Use the same assets, settings, camera transforms, world snapshots and lighting for comparisons. Keep measurements and captures in `ai-tests/`.

## Current status after phase 2

The Windows preset builds both paths. OpenGL is the default for gameplay. The Vulkan window shows a blue clear color with no game or UI. Escape or closing the window exits. Use `--renderer=vulkan` or set `renderer=vulkan` in numidium.cfg. The command line takes precedence. Return to the game with `--renderer=opengl`. An explicit Vulkan request fails with a diagnostic when support is missing. The next task is **phase 3, static interiors**.

The [VSG recipe](../extern/vsg.cmake) fetches a hash-checked 1.1.15 archive, preferring `deps/sources/VulkanSceneGraph-1.1.15.tar.gz` when available. CMake builds a static client dependency. SDL3 supplies platform extensions and the surface. VSG's native window system and runtime GLSL compiler are disabled. Plan for compiled SPIR-V assets in phase 3. Keep GPU resources alive until work completes and destroy the Vulkan surface before the SDL window.

Use `cmake --preset msvc2026-x64` and `cmake --build --preset relwithdebinfo`. Other CMake configurations can enable the client path with `-DNUMIDIUM_ENABLE_VSG=ON` and an SDK discoverable by FindVulkan. The [Windows preset bootstrap](../extern/windows/Dependencies.cmake) uses the pinned vcpkg checkout to provision headers and the import library in `deps/vulkan-vcpkg` if needed. Windows uses the system loader on demand. No Visual Studio project edits or copied driver DLLs are needed. Use `-DNUMIDIUM_ENABLE_VSG=OFF` for an OpenGL-only configuration. A server-only build skips VSG.

Run `python -B scripts/test_vsg_window.py --numidium build/msvc2026-x64/RelWithDebInfo/numidium.exe` on a Vulkan desktop. It checks invalid options, missing SDL Vulkan support, CLI and config selection, presentation, resize and exit. The stand-alone smoke command is `numidium --renderer=vulkan --vsg-smoke-test`. No game data is required. Keep display-dependent checks separate from headless CTest.

Local Windows verification on an RTX 3080 reported Vulkan 1.4 and three swapchain images. The smoke runs presented six frames across a 640×480 to 800×540 resize. An interactive check exercised minimize, restore, resize and Escape. A separate OpenGL-only configuration generated successfully with Vulkan discovery disabled.

## Responsibility and scope

Luau v2 selects game-specific assets, animations, UI, appearance, camera rules and gameplay. The game-independent engine owns loading, sampling and describing geometry, actors, poses and cameras. Each renderer owns device resources, uploads, pipelines, GPU animation, culling and presentation. Keep scene graph objects out of public Luau interfaces, saves, simulation and the network protocol. No graphics context or VSG dependency belongs on the dedicated server. Preserve Jolt collision independence.

## Phases and exit criteria

1. **Shared data, complete.** The phase 1 notes cover mesh and material descriptions, lights, cameras, collision separation and Morrowind baselines.
2. **Device and window.** Make VSG an optional client build dependency in repository CMake. Allow explicit runtime selection, exercise SDL window creation, surface, graphics and presentation queues, swapchain, clear pass, resize, minimized windows and teardown. Keep normal OpenGL play and server builds working. This is a presentation test with no game content.
3. **Static interiors.** Consume the existing render descriptions from the VFS. Add owned upload lifetimes, transforms, indexed meshes, DDS textures, UVs, material states, depth, transparency and interior lights. Compare the Imperial Prison and Balmora Guild of Mages at matched camera poses. Keep scene loading independent of GUI startup.
4. **Client UI.** Implement the existing Luau v2 draw interface, fonts, cursors, video textures, clipping, render targets and previews. Verify the intro, title, loading screen, HUD, scaling and pause menus for both games. Retain SDL input semantics.
5. **Dynamic scenes.** Track placement identity, scene changes, enable state, animated doors, passage, chains, clutter and debug collision. Check travel, pause, save and reload against the same Jolt simulation.
6. **Actors.** Move skeleton, skin weights, inverse bind data, animation sampling and attachment descriptions out of OSG-specific code. Match idle and walk clips, the prison escort, Morrowind animation, equipment and replicated actors in both backends. **Resume FaceGen here** once the actor and preview interfaces are stable. Keep morph data and evaluation reusable across renderers.
7. **Exteriors.** Compare terrain paging, distant objects, vegetation, weather, water and sky at Seyda Neen and across cell boundaries. Test sustained travel and memory usage.
8. **Effects and remaining features.** Match shadows, particles, magic effects, post-processing, screenshots, editor and tool workflows. Inventory remaining OSG and OpenGL dependencies and accessibility or platform regressions.
9. **Cutover.** Measure CPU and GPU frame time, stutter, startup and memory alongside image and gameplay parity. Validate supported platforms, packaging, multiplayer and Morrowind saves. Change the default only after parity. Retire OpenGL and remaining OSG dependencies when all consumers have successors.

Gameplay work independent of rendering can continue alongside these phases. Do not introduce renderer-specific save, mod or network requirements.
