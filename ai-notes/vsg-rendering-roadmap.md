# VulkanSceneGraph renderer migration

The current target is a VulkanSceneGraph client and editor with no OSG or OpenGL dependency. [Phase 1](vsg-rendering-phase-1.md) and the [Imperial Prison opening](oblivion-imperial-prison.md) give the original reference points. Earlier reviews below document historical builds. Their recommendations to keep two selectable renderers are superseded. Verification here covers the local Windows machine.

## Scene construction and traversal

The game renders through VulkanSceneGraph and Vulkan. The shared runtime uses GLM for CPU math. The Construction Set keeps its existing Qt and OSG viewport until the separate editor migration. The asset-loading review below describes the starting point at `0c0d205ab4`.

### Native paths

- `components/render/hierarchy.*` owns an indexed graph with stable IDs, per-path GLM transforms, absolute transforms, masks, enabled edges, inherited material state, meshes, skin poses, morphs, lights and particles. The iterative traversal checks for cycles on the current path and permits instancing. `Render::SceneSource` takes frame numbers and times. The VSG scene, models, actors, exterior and diagnostic units no longer accept OSG nodes or visitors.
- `Nif::describeHierarchy` preserves record identity. VSG builds static geometry from the NIF streams. The session interior and its actors use native transforms, animation samples, palettes, attachments and face morphs. The Luau policy still selects actor parts. The camera dimensions and presenter are supplied by the client. No duplicate OSG interior is attached.
- Eligible unanimated, unenchanted NIF placements without lights keep the gameplay transform and share a cached `Render::StaticModel` for bounds and triangle queries. Cell preloading warms the same cache. Other placements can use the native scene factory described below. Skins, specialized controllers and marker filtering still have a compatibility path. Static placements are included in scene diagnostics even though the placement has no OSG mesh children.
- World and inventory picking use finite segments against deformed triangles. World hits carry reference IDs from the selected placements, return in distance order for filtering and select terrain pages independently of the rendered camera. Object bounds, interior map bounds and groundcover bounds use the same transform convention. Preview rendering no longer installs an OSG intersection camera, dummy depth texture or OpenGL blend-state visitor.
- Terrain feeds the renderer stable page IDs, vertex and index streams, texture layers and blend maps. World placements, effects and previews publish directly from native models. VSG receives the sky and selected terrain pages directly from the simulation. The OSG scene extractor has been removed.

### Windows verification for the scene migration

- Built RelWithDebInfo x64 with the shared Visual Studio preset. All 30 CTests passed. The installed Oblivion.esm interior check found 467 references, 389 models, 336 collision entries and four portals. Logs in `ai-tests/scene/` include `finalcompile.log`, `skyfix.log`, `finalctest.log` and `installed.log`.
- The headless archive scan read 23,159 textures and 13,943 supported models without failures. It exercised finite NIF transforms and found 4,900 Morrowind models and 6,645 Oblivion models eligible for the static path. Eligibility counts cover assets in the archives. Actual use depends on placement type. See `archive.log`.
- The staged clients ran without an OSG plugin directory. `actors-final.log` records 38 skinned and 19 rigid parts, then 33 and 15, then the original counts after restoration. `dynamic-final.log` records 1,408 restored model pixels. `interiors-final.log` records two 382-instance Oblivion views and a 300-instance Morrowind view.
- Testing found a null visitor dereference in the sky transform during camera-independent map bounds and world picking. After the fix, `ui-sky.log` passed equipment, inventory preview, the Oblivion scene and title, single-player resume and pause.
### Exterior travel performance

The six-move Morrowind route with night and effects passed in 40.7 seconds after the allocation fix, with 14 terrain updates, 110 peak chunks, six distinct views and 2,752 MiB peak resident memory. The original 150-second timeout and rendering settings are unchanged. Earlier runs took about 127 seconds during migration and 309 seconds at the regression, with the latter requiring an extended timeout. Compare `ai-tests/scene/exteriors1-perf.log` and `ai-tests/vsg-exterior-h0jb8f6f/` with `ai-tests/vsg-exterior-pmrcybcv/` and `ai-tests/vsg-exterior-8njzrrk5/`. These are elapsed route times on the local RTX 3080, including loading and cell changes.

- CPU samples during the first exterior compile attributed roughly 25 of 36.5 sampled CPU seconds on the busy thread to `vsg::MemoryBufferPools::reserveMemory` and `vsg::DeviceMemory::maximumAvailableSpace`. The old paged draw setup allocated separate material, palette and weight buffers even for rigid geometry with no bone influences. VSG 1.1.15 creates individual buffers in that descriptor path and scans the growing memory pool for available space. See `ai-tests/vsg-exterior-0g8wx_9r/stacks.log`.
- `VsgActors` now shares bindings keyed by the exact material bytes and the three image and sampler identities. Animated materials, skin matrices, billboard and grass instance data retain private bindings. Empty palette and weight bindings share placeholders. The transfer task uploads aligned buffer slices allocated by VSG. Scene teardown and reference counts govern reuse.
- On the initial selection, 10,450 rigid parts used 167 cached material sets and reused them 10,283 times. The interval from initial visibility logging to the next interface frame fell from about 63 seconds to 0.68 seconds. The profile-enabled rerun also completed in about 42 seconds. `scripts/test_vsg_exteriors.py` reports elapsed time and checks for reuse in addition to its existing terrain, weather, travel and image checks.
- The three-cycle test passed all 14 moves in 68.1 seconds with 29 terrain updates, 110 peak chunks, 13 distinct views and 3,070 MiB peak resident memory. The Imperial Prison actor restoration, equipment and preview checks passed, along with all 30 CTests. See `ai-tests/scene/exteriors3-perf.log`, `actors-perf.log`, `ui-perf.log` and `perf-ctest.log`. Repeat the travel test with `scripts/test_vsg_exteriors.py` and `--cycles 1 --effects --night` or `--cycles 3 --effects --night` against the installed Morrowind data.

### Morrowind animation and equipment

- `components/render/rig.*` resolves joint names in file order, records ancestry and samples the joints used by attached skins. The pose is invalidated when another joint is bound or the skeleton changes. Native code also handles partial animation channels, mirrored offsets and filtered skin branches. Morrowind still chooses blend groups, equipment slots and custom bone markers in its animation code.
- The NIF loader now builds shared `Render::Mesh` data for skins and facial morphs. Instances keep their own joint palettes and morph weights. The world, inventory preview and triangle queries consume the same source. This removes the two extra mutable OSG geometries, graphics buffers and draw traversal from each animated drawable. The distant-object merger still adapts an undeformed mesh to OSG geometry when it needs one.
- `components/sceneutil/actorbindings.*` indexes the simulation tree for the game and editor. It replaces the visitors for indexing joints, copying skins, injecting custom bones and stripping the base model. Joint paths for head orientation, aiming and weapon launches compose live transforms with GLM. At this stage OSG still owned the controller endpoints and attachment handles.
- The shared RelWithDebInfo build and all 30 CTests passed. New cases exercise same-frame skin replacement, reparenting, triangle hits, independent expressions, sparse joint updates and mirrored offsets. Installed Morrowind tests passed for drawing weapons, character appearance, resuming the world, equipping items and the scaled inventory preview. The preview test now checks for skin, rigid and morph submissions and rejects missing stock joints. See `ai-tests/scene/rig-final.log`, `rig-ctest.log`, `weapons-rig.log`, `race-rig.log` and `ui-rig.log`.
- The inventory character region matched the previous build pixel for pixel in equipment frames 245, 330 and 410 and in preview frames 240, 330 and 420. The comparison used the stock captures in `ai-tests/vsg-ui-37porm6t` and `ai-tests/vsg-ui-h83soijq`. Disabling an actor in the Imperial Prison reduced the scene from 38 skinned and 19 rigid parts to 33 and 15. Re-enabling the actor restored the original counts. The three-cycle exterior test completed 14 moves in 68.6 seconds with 29 terrain updates, 110 peak chunks, 14 distinct views and 3,018 MiB peak resident memory. See `ai-tests/scene/actors-rig.log` and `ai-tests/scene/exteriors3-rig.log`.

### Indexed actor poses, attachments and animated collision

- `Render::ActorScene` owns local matrices, ordered children, parent links and model record IDs. The slot and generation in each `Render::SceneIndex` distinguish a removed part from its replacement. The base model owns the collision record namespace. Loading another file with the same record number cannot redirect a collision shape.
- `MWRender::AnimationPose` samples the active clips, authored NIF tracks, visibility, facial weights, path, roll, look-at and aim adjustments in parent order. Named joints and root motion use the rig index. The world and character previews request an explicit pose. Skinning, animated collision and projectile placement read the same indexed model transforms. Only world-space queries apply the actor placement.
- Part holders remove a mounted branch by index. The actor owns the quiver slots, arrows, shields, scabbards and fallback meshes through this hierarchy. Nested mounts detach from their actual owner. Game-specific slot, clock and weapon decisions stay in the animation producers.
- `SceneUtil::ActorBindings` imports a model or mounted branch from the existing instance factory. On topology changes the pose takes the supported controllers off the callback chain after the game assigns their clocks. The adapter mirrors matrices and child edges to the legacy nodes for rendering, effects and picking. Changing clips alone does not rescan callback chains.

- The shared RelWithDebInfo build passed all 31 CTests, including `numidium-animation-pose` and `numidium-render-data`. These exercise explicit clip and embedded sampling, root accumulation, repeated aim, stale slot reuse, nested detach, multiple parents and file-local collision IDs. See `ai-tests/scene/indexed-final.log` and `indexed-final-ctest.log`.
- Morrowind equipment and scaled previews passed. Against `ai-tests/vsg-ui-h83soijq`, the corresponding regions in `ai-tests/vsg-ui-vjb1yepr` differed at 15 of 22,800 pixels in helmet frame 245, 6 of 22,800 in armor frame 410 and 4 of 2,697 in each scaled preview frame 240, 330 and 420. Equipment frame 330 caught different steps of the timed helmet toggle. The Imperial Prison actor test went from 38 skins and 19 rigid parts to 33 and 15, then back to 38 and 19. The dynamic collision overlay counts were 2,855, 1,950 and 2,855. See the `*-index-final.log` files in `ai-tests/scene`.
- Stock weapon poses, character appearance and world resume passed. The three-cycle nighttime exterior run with effects completed all 14 moves in 67.6 seconds with 28 terrain updates, 110 peak chunks, 13 distinct views and 3,081 MiB peak resident memory. The previous run took 68.6 seconds and peaked at 3,018 MiB. These are individual runs with different capture timing.

### Native model instances and animation tracks

- `Resource::SceneManager::getSceneModel` reads the parsed asset directly. `Resource::SceneModel` stores a parent-first hierarchy, record IDs, names, surfaces, shared geometry, transform tracks and switches. The cache remembers unsupported templates until expiry. Fixed instances can share the entire model. Changing instances get independent transforms, switch edges, bounds and interpolation cursors. The immutable meshes and texture data remain shared.
- The factory handles rigid NIF hierarchies with supported transform controllers, rigid Collada models and the existing SpeedTree billboard representation. The static NIF draw grid stays in use for eligible fixed placements. A live instance is presented only once. Cell preloading and inactive bounds queries use the native caches. The world selects the night/day and harvest states. The shared model only selects an indexed child.
- A native `ActorBindings` builds record and joint indices from model data. Pose publication writes directly to that instance. The frame binding links native branches under the placement, keeps stable IDs while the same model is mounted, and maps hits back to the owning placement. Rigid gear and ammunition use one placement handle under the parent rig where the part needs no extra sockets or effects. Left-side mirroring and authored bone offsets are applied at the handle.
- Stream-helper KF tracks and Assimp transform channels are sampled with per-player cursors and explicit clocks. No animation manager, bone update callback or OSG keyframe object is constructed to extract these clips. The Collada sidecar is read once per cached source. Oblivion controller sequences continue to use `Nif::ActorClip`.
- RelWithDebInfo x64 built all configured targets and passed 31 CTests. Coverage includes direct poses, local collision records, nonuniform scale, independent instances, switches, placement picking and removal. The optional archive test constructed native templates for 4,939 of 5,798 NIFs in Morrowind.bsa and 6,655 of 8,032 in Oblivion - Meshes.bsa. Three and five of those respectively have embedded transform tracks. The scanner also sampled 2,370 tracks from 97 Morrowind KF files and 121,476 tracks from 1,843 Oblivion KF files. These are construction and sampling checks. The full Oblivion archive scan also built 113 SpeedTree billboards from the top-level trees directory. The selected archives left 43 Morrowind and 23 Oblivion texture lookups unresolved. These runs did not mount loose data or expansion files. See `ai-tests/scene/native5.log`, `native5-ctest.log` and `factory/`.
- The additional render tests exercise animated Collada import, separation of weighted and rigid templates, and native tree cards. The staged client ran without OSG file plugins. The interior tests produced two 382-instance Oblivion scenes and a 300-instance Morrowind scene. Disabling and restoring the Imperial Prison actor changed the skin and rigid counts from 38 and 19 to 33 and 15 and back. The collision overlay returned from 1,950 to its starting count of 2,855 with 1,408 model pixels restored.
- Morrowind equipment, scaled previews, weapon poses, race selection and world resume passed. Matching the visible states in `ai-tests/vsg-ui-vjb1yepr` and `ai-tests/vsg-ui-_b0rri60`, the armor region in frames 410 and 330 matched at all 22,800 pixels. The scaled preview regions at 240, 330 and 420 matched at all 2,697 pixels. A tooltip covered the top of the new helmet capture. The region below the tooltip differed at one of 19,800 pixels.
- The final nighttime exterior run with effects completed 14 moves in 45.0 seconds with 20 terrain updates, 110 peak chunks, 28 distinct views and 3,212 MiB peak resident memory. Earlier runs of this migration took 45.5 and 49.1 seconds. View counts, capture timing and memory varied. See `ai-tests/scene/*-native5.log` and `factory/trees.log`.

### Native actor rigs, deformation and attachments

- SceneModel now imports NIF skin weights, inverse binds, morph targets and their clocks, and weighted Collada meshes. Instances can select and reindex part branches or retain just the rig. ActorBindings resolves the host palette, custom bones, mounted branches and nested sockets by index. Rendering, bounds and triangle picking use the posed geometry. Actor and cell preloading share the native model cache.
- Supported first-person and third-person rigs, creature meshes, body parts, heads, equipment, weapons, sheaths, arrows and quivers use this path. The mount handles mirroring, BoneOffset and light orientation. Face and weapon clocks remain independent. Removing a parent drops nested attachments and invalidates their handles.
- RelWithDebInfo x64 built all configured targets and passed 31 CTests. New coverage exercises weighted Collada, pose and morph sampling, custom bones, independent clocks, deformed picking and nested socket removal. The isolated archive scans built 5,484 of 5,798 Morrowind NIFs (380 skinned, 189 morphed) and 7,406 of 8,032 Oblivion NIFs (709 skinned, 33 morphed). The scans sampled 2,370 and 121,476 KF tracks respectively. They measure construction and sampling only. Without loose files or expansions, 45 and 24 texture lookups respectively remained unresolved. See `ai-tests/scene/skins4.log`, `skins-ctest.log` and `skins-final/`.
- The staged Vulkan client without OSG file plugins passed both games' interiors, Imperial Prison actor removal and restoration, collision overlays, Morrowind equipment, scaled previews, weapons, race selection and world resume. Compared with `ai-tests/vsg-ui-_b0rri60`, the matching equipment regions in `vsg-ui-p3htawsp` differed at 3, 3 and 5 of 22,800 pixels in frames 200, 245 and 330. Scaled previews in `vsg-ui-d8lsuax7` differed at one of 2,697 pixels in each of frames 240, 330 and 420. Nighttime travel with effects took 44.5 seconds for 14 moves with 19 terrain updates, 110 peak chunks, 27 distinct views and 3,050 MiB peak resident memory. This is a single run. See `ai-tests/scene/*-skins.log` and `ui-dense.log`.

### Native controller chains, equipment and effects

- Actors publish one indexed presentation hierarchy. Equipment, clothing, quivers, arrows, sheaths, camera targets, slot picking, texture reports and script node queries use native branches. Rig and socket proxy nodes are gone from this path. Attached and free effects, glow, fades and equipped or hidden lights publish through native scene data.
- SceneModel shares the imported source and gives each instance its own controller state. The importer handles linked visibility, UV, texture flip and transform, alpha, material color, path, look-at, roll and particle controllers, plus shared child paths and combined skin and morph streams. Native actor, object and effect paths use the VFS error marker or embedded marker for failed imports. They no longer retry the same asset in the OSG loader.
- RelWithDebInfo x64 built all configured targets and passed all 31 CTests. Tests cover the marker, controller chains, per-instance time, visibility, fades, indexed mounting and posed picking. See `ai-tests/scene/ctrl11.log`, `ctrl11-ctest.log` and `ctrl11/`.
- The isolated Morrowind archive yielded 5,789 models including 409 skinned and 208 morphed, plus seven transform-only scenes. The other two of 5,798 files, `meshes/i/tx_crystal_02.nif` and `tx_crystal_03.nif`, contain pixel data only. Oblivion yielded 7,994 models including 731 skinned and 52 morphed, plus 38 transform-only scenes, covering all 8,032 NIFs. The scans sampled 2,370 and 121,476 KF tracks respectively. Isolated archives left 45 and 115 texture lookups unresolved, including 89 Oblivion menu paths. The scans check construction and sampling. Playback accuracy still needs scene-specific checks.
- Without OSG file plugins the staged Vulkan client passed both interiors, actor removal and restoration, collision overlays, Morrowind equipment, scaled previews, weapons, race selection and world resume. Against the previous captures in `vsg-ui-p3htawsp` and `vsg-ui-d8lsuax7`, matching crops in `ai-tests/vsg-ui-p3wrk6sv` differed by 0, 0 and 1 of 22,800 pixels in equipment frames 200, 245 and 330 and zero of 2,697 in each scaled preview.
- The first travel tests exposed an enchantment texture change rebuilding draws each frame. One 14-move run logged 236 actor list rebuilds and eight distinct captures. VSG now precompiles the texture sequence and switches immutable descriptor sets while sharing the draw, palette and material buffers. The travel test checks rebuild frequency. Afterward 14 nighttime moves with effects took 44.1 seconds with 19 terrain updates, 110 peak chunks, 35 actor list rebuilds, 26 distinct captures and 3,221 MiB peak resident memory. The previous build recorded 44.5 seconds, 32 rebuilds, 27 captures and 3,050 MiB. These are single runs, with a 171 MiB higher observed peak to monitor. See `ai-tests/scene/*-ctrl11.log`.

### Native placements, frame updates and projectiles

- `SceneUtil::Placement` owns the transform, mask, shared model and child placements independently of OSG nodes. `PlacementSource` publishes indexed hierarchies with stable IDs. It refreshes poses, surfaces, particles, bounds and masks without rebuilding the hierarchy until its structure changes. Gameplay still uses OSG math at the boundary.
- World references, the player, camera tracking, native bounds, scene dumps, equipment picking, previews and Luau viewport models now consume these placements. Segment queries test live placements directly, merge the results with selected terrain and object pages, then apply the existing ignore and filtering rules. Local maps derive interior bounds from the current cell's placements. Exterior projections include terrain heights and a vertical margin for neighboring paged geometry. The existing fog-of-war padding and rotation stay intact.
- The frame loop no longer traverses the camera subtree. The renderer evaluates actor poses before updating the camera. Preview owners explicitly sample their own poses. The global update visitor, preview callback, world uniform callbacks and the native model adapter on the old transform are removed. Weather particle processors still run separately inside their legacy source.
- The projectile simulation stores position and orientation independently of visuals. The existing projectile manager and Luau v2 scene model service use the same native effect model for timed transforms, named mounts, lights and glow. The renderer tracks externally owned effects weakly. Dropping the simulation handle removes the visual at the next publication. No public Luau signatures or save formats changed.
- RelWithDebInfo x64 built all configured targets and passed all 31 CTests. Coverage includes transform composition, masked bounds, deformed triangle picking, cycle rejection, identity on reparenting, model replacement and detached branch removal. The staged client without OSG plugins passed both interiors, actor and collision overlay restoration, equipment and scaled previews. Matching equipment crops in frames 200, 245 and 330 and preview crops in 240, 330 and 420 in `ai-tests/vsg-ui-furwfmds` matched `vsg-ui-p3wrk6sv` exactly. The guild test caught a dependency on the old scene root in map bounds. After the fix the map tile and timed projectile and impact lifecycle passed. The expanded guild fixture in `scripts/test_render_baseline.py` uses the stock frost projectile, enchanted iron knife, two Dummy mounts in `vfx_pattern02.nif`, projectile light and impact. The logged effect root count went from 2 to 3 to 1 to 0, with 30 then 60 rigid draws before teardown. See `ai-tests/render-baseline-onft_a6t/guild/client.log`. Weapons, race selection and returning to the world passed.
- The 14-move nighttime Seyda Neen route with effects took 43.0 seconds, with 19 terrain updates, 110 peak chunks, 30 distinct captures, 33 actor rebuilds and 2,821 MiB peak resident memory. The previous run took 44.1 seconds and peaked at 3,221 MiB. Single runs cannot establish a speedup. See `ai-tests/scene/place6.log`, `place6-ctest.log` and `*-place6.log`. These checks cover specific scenes and rendered effects. In-flight projectile save and restore and all modded controller combinations were not exhaustively exercised.

### Exterior scene production and VSG traversal

The client uses VulkanSceneGraph to render the world with Vulkan. Numidium keeps simulation data in ordinary C++ structures. For example, a placed tree has a transform, mesh and reference ID. The client can test a ray against that mesh without asking a graphics device or walking the VSG draw graph. In this roadmap, “native” refers to these Numidium structures. VSG owns the render graph, GPU resources and draw commands.

- **Sky and weather.** The sky manager reads dome geometry from the model cache, applies the original vertex alpha ramps on private meshes and sends the atmosphere, cloud layers, star rotation, sunlight and two moons to VSG. The Vulkan atmosphere shader uses the phase textures, circular masks, angular sizes, shadow blends and scripted Secunda tint. Weather NIFs use the animation and particle controllers. Rain uses camera-relative sprites with wind, lifetime, emission and fade. The game supplies the eye position, visibility mask and underwater state.
- **Terrain.** The quadtree owns its children and returns typed selections. Vertex streams, stitched indices, UVs and ESM3 and ESM4 blend maps reach VSG without OSG geometry or image construction. The editor converts the shared data in its own terrain grid. The game draws diagnostic cell and chunk boundaries in the Vulkan terrain shader. Loaded Morrowind cells without LAND keep their default terrain.
- **Objects and groundcover.** Pages hold placements with shared model data, reference IDs, grass instance transforms and tree billboard groups. Stateful active objects keep live owners. The renderer reuses VSG material bindings and unchanged land tiles. The old CPU optimizer and its merge-cost heuristics no longer group page geometry. Track draw counts and cell-change frame times on dense modded landscapes.
- **Picking and tests.** Rays use the selected land and active object placements. The OSG frame extractor, its particle traversal, the merged vertex-offset markers and the height-cull visitor were removed. The tests exercise nested transforms, page masks and changes, deformed picking, terrain stitching, marker export and weather-specific sprite submission.

### Exterior verification on Windows x64

- The RelWithDebInfo build passed all configured targets, including the editor. All 31 CTests passed twice with the new topology tests. Earlier server-world runs hit an intermittent Windows rename denial in different test profiles. The isolated rerun and subsequent full runs passed without a server code change.
- The staged client without OSG file plugins passed the Morrowind guild projectile and effects fixture, both games' interiors, Oblivion actor and collision restoration, equipment, preview, weapon, race selection and world resumption checks. See `ai-tests/scene/*-paging5.log`. The final terrain-only follow-up restored default ESM3 land for missing records, cleaned up page signatures and reran the build, CTest and exterior checks. See `ai-tests/scene/paging6.log` and `paging6-ctest.log`.
- The 14-move Seyda Neen route at midnight with effects took 44.6 seconds, with 17 terrain updates, 110 peak chunks, 26 distinct views, 29 actor rebuilds and 2,806 MiB peak resident memory. The logs show seven star field parts, two full moon phase bindings and up to 1,051 weather sprites at buffer growth. The comparable placement-stage route took 43.0 seconds. First selection now reports 21,286 rigid parts compared with 10,461 in the sky-only run. VSG reused 21,058 material bindings. Profile batching and page-change stalls before claiming parity in frame times. See `ai-tests/vsg-exterior-0wv8afny/numidium.log` and `ai-tests/vsg-exterior-zg_dl3oh/numidium.log`.
- The six-move daytime route took 26.0 seconds with 11 distinct captures and 2,975 MiB peak resident memory. Frame 240 in `ai-tests/vsg-exterior-_g4pcyvc/userdata/screenshots` shows visible rain against the trees.
- These checks do not establish pixel parity across lunar phases, snow, ash storms, modded groundcover or all exterior worldspaces. The Construction Set compiled but was not tested interactively.

### Deferred visual review

- Morrowind NPC hair can appear transparent around the head when water lies in the same viewing direction. Reproduce at a fixed camera position, then repeat with the water surface out of frame and shader water disabled. Compare depth, alpha testing, transparent draw order and water compositing. This is a reported symptom. The cause has not been established.

### Camera, frame management and actor bindings

- The engine owns the frame loop and VSG presenter. The loop keeps drawable dimensions, visibility and update masks, reference time and simulation time. A loading frame advances the frame counter while preserving simulation time. The presenter receives `Render::FrameTime` directly. VSG owns GPU frame stamps, command graphs and rendering cameras. No OSG camera, frame stamp or scene traversal is involved in the client frame loop.
- Camera tracking resolves the animated head after pose updates. CPU picking and Luau projection use GLM matrices built from the same view and perspective passed to VSG. CPU clip depth runs from −1 to 1. VSG handles reversed Vulkan depth and Y orientation. Inventory, character creation, local maps and Luau previews use GLM view and projection matrices. The UI still holds texture handles.
- `ActorBindings` accepts indexed scene models only. Pose blending samples authored tracks and active clips, applies procedural rotation and accumulation and publishes the pose to the model. Mounted equipment refreshes its transform even when the set of parts stays the same. Skeleton and node helpers used by the editor and legacy scene factories are separate. No Luau signatures or save formats changed.
- Windows RelWithDebInfo x64 built successfully and all 31 CTests passed. The staged Vulkan client ran without OSG file plugins. The three fixed interior captures matched the previous run byte for byte. Title, scene travel, resume, pause, previews, equipment, weapons, race selection, actor restoration and collision overlay restoration passed. The sampled preview and equipment regions differed by at most one level per color channel. See `ai-tests/scene/frame5-ctest.log` and `ai-tests/scene/*-frame5.log`. The editor compiled but was not tested interactively.
- Balmora guild with effects measured 3.26 ms median and 3.97 ms p95, compared with 3.01 and 3.73 ms previously. The nighttime exterior route completed 14 moves in 45.0 seconds at 2,903 MiB peak resident memory and 110 peak chunks, compared with 44.6 seconds, 2,806 MiB and 110 chunks. These are individual runs.

### Runtime scene factories and lighting

- The client uses one `Resource::SceneManager` cache for immutable indexed models. Mutable instances share source assets and own independent animation state. Weather, sky, actor preload, console model checks, effects and Luau scene model creation use this path. Missing content uses a VFS marker or the embedded marker. The Construction Set explicitly initializes `EditorSceneManager` for its remaining OSG views, skeletons, materials and terrain grid.
- The client supplies ambient and directional light values directly to VSG. Night Eye contributes to the ambient value used for drawing. VSG combines placed, equipment and effect lights in eye space, culls by the final frustum, fades with camera distance and keeps signed light colors. Placed and carried pulses and flicker use the simulation clock. A paused frame holds the previous intensity.
- The forward light buffer holds up to 128 visible sources. Over budget, larger apparent sources take priority. The Max Lights setting caps contributing lights per fragment for meshes, terrain and water highlights. The non-classic radius multiplier extends the cutoff while preserving intensity near the source. This changes how far warm lights reach into the Imperial Prison. No clustered light grid is implemented. The Luau capability query returns false. Public API signatures are unchanged.
- The client no longer creates the OSG light root, shared shader state, cull callbacks or node templates for game models. Removed unused glow, texture override and postprocessing state callbacks. The effect parser retains its existing uniform declarations. Reload commands continue to target the postprocessor. Compiled VSG pipelines still require a shader build.
- Windows RelWithDebInfo x64 built successfully. All 31 CTests passed, including the scene cache, light selection and client import checks. The staged client ran with just `osg.dll` from OSG and no OSG plugins. All three interior captures matched the build before the last postprocessing callback removal byte for byte. Balmora guild with effects measured 2.67 ms median and 3.54 ms p95 in one run. See `ai-tests/scene/lighting5-ctest.log` and `ai-tests/scene/*-lighting5.log`.
- The wider Vulkan checks before that callback removal passed for title, scene travel, resume, pause, previews, equipment, weapons, race selection, actor restoration and collision overlay restoration. Nighttime exterior travel completed 14 moves in 46.2 seconds at 2,776 MiB peak resident memory and 110 peak chunks. See `ai-tests/scene/*-lighting4.log`. The Construction Set built but was not tested interactively.

### Runtime dependency retirement

- Physics, navigation tiles, Recast meshes, agent routes and path grids publish colored line and triangle batches. VSG draws those batches directly. A completed navigation tile can be replaced without mutating the geometry of a submitted frame.
- UI batches retain file textures and live map and preview targets by shared ownership. SDL cursor and palette reads decode the top mip of RGBA8, BC1, BC2 and BC3 images on the CPU. The Vulkan upload path handles additional formats. Effect declarations keep typed sampler and shader data without legacy graphics objects.
- Packed GLM coordinates, bounds and rotations replace OSG values in game code, shared assets, navigation, physics, networking, script bindings and persistence. Gameplay rotations compose in application order. Saved quaternion components remain in W, X, Y, Z order. Luau API signatures are unchanged.
- The game and dedicated server use the shared components library. The Construction Set and its graph fixtures link the separate numidium-editor-graphics library. With BUILD_OPENCS and BUILD_OPENCS_TESTS off, the game, server and standalone render tests build without OSG or OpenGL discovery. The Windows import checks walk application-local DLLs recursively. The client must import Vulkan and the server must stay graphics-free.

### Windows verification of runtime retirement

- Built RelWithDebInfo x64 with the Construction Set enabled. All 31 CTests passed. Built the client, server and standalone renderer tests again in an independent configuration with editor targets disabled and both OpenSceneGraph and OpenGL package discovery disabled. All four focused CTests passed. In each build, MSVC input tracking showed zero OSG, OpenThreads or GL headers for components, the client library, the client executable, networking and the server. See `ai-tests/scene/values9-ctest.log` and `ai-tests/scene/noedit4-ctest.log`.
- Compiled the changed optional GoogleTest sources with the local GoogleTest 1.11 sources and the project's test main. All 365 tests passed, including collision loading, navigation, math, effect parsing and editor model fixtures. See `ai-tests/scene/optional/run2.log`. The Construction Set opened and closed its startup window using a disposable profile. Interactive editing was not exercised.
- Without OSG or OpenThreads DLLs, the three fixed interior captures matched the pre-migration lighting build byte for byte. The in-game runs passed title, scene travel, pause, single-player resume, equipment, previews, weapons, race selection, actors and collision overlay restoration. The nighttime exterior route completed 14 moves in 47.1 seconds at 2,895 MiB peak resident memory and 110 peak chunks. The independent build passed window checks, Morrowind map restoration and Oblivion multiplayer joins and departures. See `ai-tests/scene/*-values6.log` and `ai-tests/scene/*-noedit3.log`.
- After correcting the first-frame edge counter, the navigation run reported 12,413 edges and collision restoration passed again. With compilation finished, the Balmora guild run with effects measured 2.62 ms median and 3.30 ms p95. This is one local sample. See `ai-tests/scene/*-values9.log`.

### Remaining editor work

The Construction Set retains its current renderer by request. A separate editor migration needs a VSG surface for Qt, document views and camera controls, model and terrain previews, picking and selection handles, brush drawing and path grids. Retire the editor graphics library, Qt OpenGL widget, editor fixtures and packaging dependencies after those views work. Keep modded controllers and weather particle spaces on the gameplay verification list.

## Asset loading retirement (historical)

Runtime file readers no longer use osgDB or its plugins. Model parsing, texture decoding and collision extraction can run in a process with no OSG, OpenGL or Vulkan DLLs. The client and editor still construct OSG nodes after loading. The older dependency lists below describe earlier builds.

- `Resource::readModel` returns parsed NIF, SpeedTree or Collada data from the VFS. Collada uses Assimp 6.0.6, pinned in `extern/assimp.cmake` with just the Collada importer enabled. Windows builds ship its DLL. Texture references resolve through the VFS. The importer does not open external files. The scene adapter handles materials, transforms, skinning, animation tracks and body part metadata.
- `Resource::ImageManager` caches owned `Render::Texture` data. The loaders cover DDS, KTX 1, TGA, BMP, PNG, JPEG and embedded NIF images. Vulkan receives the decoded texture or compressed mip chain directly. Existing scene consumers use a view that retains the source bytes. Unsupported layouts still take the warning-texture path.
- Physics and navigation load NIF and Collada collision without constructing a visual scene. Collada prefers authored collision triangles and falls back to the visible mesh. The navigation tool still imports OSG matrix and quaternion functions.
- The optional legacy component snapshot tests retain OSG serializers. Runtime support for .osg, .osgt, .osgb, .osgx and .osg2 stays retired.

### Windows verification

- The RelWithDebInfo preset built all targets and passed 30 CTests. The recursive dependency checks now include `numidium-asset-test` and `numidium-collisionobjecttool`. The client check rejects a direct osgDB import. Fixtures cover truncated textures, mipmaps, palettes, Collada transforms, weighted body parts, collision selection and sharing static scene state.
- Run `numidium-asset-test` with BSA paths as positional arguments to exercise the VFS readers. Morrowind.bsa and Oblivion’s compressed texture and mesh archives yielded 23,159 decoded textures and 13,943 parsed models with zero failures. The scan checks decoding and parsing. It does not assess visual fidelity. See `ai-tests/assets/all-archive.log`.
- A staged client without an OSG plugin directory passed title, prison, equipment, preview, single-player resume, pause and actor checks. The installed Oblivion.esm interior test found 467 references, 389 models, 336 collision entries and four portals. Local logs are in `ai-tests/assets/` under `ui2.log`, `actor.log`, `installed.log` and `finalctest.log`.

### Next dependency identified at the time

Replace the scene construction and traversal used by `NifOsg`, `SptOsg`, `SceneUtil::instantiateCollada`, `Resource::SceneManager` and the frame extractor. Preserve animation, material state, bounds, picking, character attachments and particles when switching their consumers to native data. Shared math headers, editor views and optional serializer tests also remain before CMake can drop OSG entirely.

## Dependency retirement after the lighting pass (historical)

Status at `10722356b0` on Windows x64. The game presents through VSG and Vulkan. The client, tools and Construction Set still require OSG. The previous phase reviews below describe earlier states.

### Changes verified in this pass

- Both bundled OSG models were converted to NIF. The engine embeds `components/resource/errormarker.nif` and the editor packages `files/opencs/selectionmarker.nif`. Runtime content no longer supports .osg, .osgt, .osgb, .osgx or .osg2 models. Mods using those files need converted meshes and updated references. NIF and Collada remain supported.
- The scene graph diagnostic writes `numidium.vsgt`. It preserves diagnostic hierarchy, names, node types, masks and transforms. It does not export a complete renderable model or preserve every OSG attribute. Only the optional legacy component fixtures still require OSG model serializers.
- The server reads NIF animation tracks directly. GLM handles placement, collision transforms, sampled actor poses, inverse bind matrices, bone palettes and skin deformation. Shared render data and settings no longer name OSG types. The live skeleton still reads local transforms from OSG nodes.
- Frame statistics, startup PNGs, FFmpeg frames, screenshot encoding, UI pixel buffers, Vulkan map tiles, fog and the saved exploration atlas use native data. Texture loading for general model materials still uses OSG image readers.
- MSVC CTest recursively checks deployed DLL dependencies for `numidium-server`, `niftest` and `numidium-esmloader-test`. All three run without graphics DLLs. Their shared source libraries still require OSG headers at build time.

### Remaining dependencies in removal order

1. Replace the OSG node and state output of `components/nifosg` and `components/resource`. Preserve mesh bounds, material and texture state, animation targets, collision metadata and Collada imports. Move the navigation and collision tools off the scene manager used for non-NIF collision. A clean runtime plugin directory still contains osgDB readers for BMP, DAE, DDS, FreeType, JPEG, KTX, PNG and TGA.
2. Replace the traversal in `components/sceneutil/frameextractor.hpp` with owned transform hierarchies, animation updates, morph streams and particle simulation. Move terrain, picking, preview scenes and remaining UI textures to those data. Port remaining OSG math in gameplay, navigation and physics. The physics worker test still uses client scene types.
3. Replace the Construction Set's osgViewer and Qt OpenGL views with Vulkan views. Check model preview, picking, selection handles, placement and terrain editing interactively before retiring the editor dependencies.
4. Remove OSG discovery, osgQt, OpenGL linkage, serializer fixtures and staging rules once their consumers have been replaced. Verify a fresh configure without OSG installed, clean staging, recursive imports and real game profiles. The current client still imports osg, osgDB, osgUtil, osgAnimation and osgParticle. osg itself imports OPENGL32. The editor also imports osgViewer, osgGA, osgText and Qt6OpenGLWidgets.

A source inventory using `rg -l '#include <osg|\bosg(::|[A-Z]\w*::)' -g '*.cpp' -g '*.hpp'` found 242 files in apps/numidium, 266 in components and 56 in apps/opencs. This includes mathematical types and forward declarations.

### Local verification

- RelWithDebInfo ALL_BUILD succeeded and all 27 preset tests passed. A non-incremental relink cleared a stale COFF linker error in the two tools. See `ai-tests/retire/actor2.log` and `ai-tests/retire/finalctest.log`.
- The installed Oblivion test loaded 467 prison references, 389 models, 336 collision entries and four portals. The escort visibility test measured 18,617 changed pixels across hide and show captures. See `ai-tests/retire/installed.log` and `ai-tests/retire/actor-check.log`.
- An isolated runtime without OSG model serializers passed title, prison, single-player resume, pause, preview and equipment. See `ai-tests/retire/ui-settings.log`. The final actor build also passed the prison, preview and equipment reruns in `ai-tests/retire/actor-ui.log`. Private UI tests now count the world UI's frames after world entry so loading does not consume the interaction window.
- Morrowind's saved 756 by 846 exploration atlas matched the pre-conversion pixels and fog matched byte for byte in `ai-tests/renderer-sessions-_4ta8egq` and `ai-tests/renderer-sessions-r9hk_er0`. These local profiles are disposable.

## Vulkan lighting and atmosphere, phases 22.1 through 22.7

Use the preserved OpenGL executable for comparisons. Judge changes by visibility, motion stability, frame time and the intended lighting of each scene. An exact pixel match is optional. Keep material and camera math in the renderer and keep game weather, colours and sky assets upstream.

- **22.1 Fog.** The shared environment shader handles view depth, radial and exponential distance, zero-width transitions, additive materials and submerged portions of rays. The existing fog manager supplies the active colour and range. Groundcover retains the wind and time channels.
- **22.2 Cascades.** Each light camera writes one layer of a reverse-depth array. The renderer supports one to eight layers and 64 to 4096 texels per side. The configured uniform/logarithmic ratio and bias determine the splits. Texel snapping and an off-centre guard band stabilize the projection. Each layer has its own indirect draw range. Three workers record the passes before reflection and main view submission.
- **22.3 Lighting.** Materials evaluate direct diffuse and specular sunlight with the shadow factor before fog and display conversion. Local lights, ambient, emission and glow stay independent. Reflections transform their samples into the main camera's lighting space.
- **22.4 Shadow quality.** Reverse-depth slope and constant bias, normal offset, optional front-face culling, alpha cutouts, percentage-closer filtering, overlapping cascade transitions and distance fading use the existing settings. Indoor shadow maps include eligible characters and the player. Exterior maps can also include terrain and objects. First-person geometry, particles, distant billboards and groundcover stay out of the caster list. The orthographic fit differs from legacy perspective shadow warping.
- **22.5 Sky and water fog.** The renderer reads the atmosphere and cloud meshes with their vertex alpha, UVs, weather colours and rotations. The visible disc follows the sky orbit and weather separately from the directional light. A sky render target supplies the optional quadratic distance blend. The sky and reflection passes turn off underwater and resume above the surface.
- **22.6 Water.** Shader water has dielectric Fresnel, depth-checked refraction, shore suppression, planar reflections with sky, rain rings, contact ripples, sunlight scattering and separate solar and point highlights. The animated texture path remains available. The build embeds the shaders, including the shared Fresnel function.
- **22.7 Verification.** The shared preset built and all 23 CTest cases passed. The isolated eight-layer run combined exponential fog, a 320 by 180 sky, non-default offsets, culling, hierarchical visibility and temporal reconstruction. The single-layer run used Addamasartus. Reproduce with `scripts/test_render_baseline.py --scene seyda --effects --atmosphere --cascades 8 --visibility hierarchical --reconstruction` or `--scene cave --effects --cascades 1` plus the normal executable and data arguments.

Local verification artifacts under `ai-tests/` include `render-baseline-w1u9es7r` and `render-baseline-m4xrhkne` from the layer checks. The final `test_vsg_exteriors.py --night --effects --cycles 1` run in `vsg-exterior-wuk6w8wd` passed rain, night, 110 peak chunks and six travel moves. In `water-camera-vxfjviae` the camera moved below the water to Z -113 and returned to Z 215. The reflection and sky targets switched off and back on. The Imperial Prison actor test in `vsg-actors-0kn7u94v` found 18,696 changed pixels when the escort was hidden and restored.

### Matched camera measurements

One local 1280 by 720 run on the RTX 3080 with 300 steady frame intervals per case. See `ai-tests/renderer-comparison-0uv4tchg/comparison.json`. Each pair shows OpenGL followed by Vulkan. The Vulkan run uses hierarchical visibility. GPU intervals use each renderer's own timestamps. Small timing differences can vary between runs. The image metric is the mean absolute per-channel error of save previews, from 0 to 255. Actor movement and water animation can change between captures.

| Scene | Effects | Median ms | p95 ms | GPU ms | Process CPU ms/frame | Peak resident MiB | RGB error |
|---|---|---|---|---|---|---|---|
| Guild | Off | 2.82 / 2.87 | 4.49 / 3.70 | 0.72 / 0.42 | 4.79 / 3.75 | 883 / 965 | 2.54 |
| Guild | On | 2.60 / 2.60 | 3.96 / 3.51 | 1.06 / 0.54 | 5.10 / 3.59 | 887 / 977 | 2.43 |
| Seyda Neen | Off | 3.92 / 4.92 | 8.03 / 8.27 | 1.77 / 1.27 | 12.34 / 12.60 | 1133 / 1366 | 1.89 |
| Seyda Neen | On | 5.27 / 6.02 | 8.52 / 9.59 | 3.47 / 1.69 | 17.45 / 18.85 | 1134 / 1382 | 5.39 |

The exterior error was 9.27 with default settings and 14.79 with effects in the earlier cutover comparison. Tree and fence shadows still differ in coverage. The final effects run showed one Vulkan exterior interval above 16.67 ms. Median outdoor frame time and peak memory remain higher under Vulkan despite the shorter GPU interval. The next performance investigation should isolate CPU work for scene preparation and submission with different caster counts. Keep these timings separate from runs with screenshot readback enabled.

### Foliage shadow follow-up

The matched Seyda Neen view exposed a gap in the shadow pass. The `flora_bc_tree_02.nif` leaf cards in Morrowind.bsa use blending without an explicit alpha test. The previous depth pass dropped those cards entirely. The shared depth shader now averages four smaller texture footprints per shadow texel and applies a 50% cutoff to the resulting opacity for ordinary blended materials. Explicit material tests retain their own comparison and threshold. Additive effects and stars are excluded.

The new capture is in `ai-tests/render-baseline-5x07ug80`. Compare its `seyda.jpg` to the two `1-effects` previews in `ai-tests/renderer-comparison-0uv4tchg`. All used the same camera. The mean absolute RGB difference from the preserved OpenGL preview dropped from 10.53 to 1.33 in the ground region (110,145) to (345,207) and from 5.39 to 3.68 across the full preview. The capture verifies dappled canopy shadows. It does not measure stability during camera motion.

## Retirement work, phases 15–23

### 15–17. Client startup, presentation and frame ownership

Vulkan is required for the desktop client. CMake builds the VSG dependency through the repository recipe. The launcher no longer offers a renderer selector. An old `renderer=opengl` profile warns and runs Vulkan. A missing Vulkan device is an error. Use `--vsg-smoke-test` for the standalone device check. The normal start-cell path runs the game.

SDL supplies input and window events directly. The engine clock drives the update visitor, UI collection and presentation. The client no longer creates an OSG viewer, GL context or GL swapchain. VSG owns first-person rendering, scene capture, reflection, shadow and post passes. The old GL framebuffer pipeline, stereo renderer and viewer statistics overlay have been removed. Vulkan stereo and a replacement for the viewer overlay are outstanding features. The VSG post chain supports the effects listed below. Arbitrary legacy GLSL effects still need ports.

Preserve the pre-cutover executable separately. The local reference is `ai-tests/vsg/stage14/numidium.exe`. Pass it with `--reference` to `scripts/test_renderer_comparison.py` or `scripts/test_renderer_sessions.py`. Do not use the current executable as an OpenGL reference.

### 18–20. Resources, animation and world UI

- The client uses SPIR-V embedded by CMake. It no longer sets an OSG shader directory. Material discovery still resolves texture bindings and alpha cutoffs without attaching an OSG program. Only editor and asset-test builds copy the compatibility shader directory. The removed precipitation depth camera has no equivalent for fine-grained shelter occlusion yet.
- The water surface samples authored texture frames on the simulation clock. Actor contacts feed a bounded ripple history. Terrain paging provides stitched vertices and UVs to VSG and skips the GL composite texture queue. The editor grid still builds drawable material passes.
- MyGUI submits vertex batches to Vulkan. Loading backgrounds, saves and screenshots use native capture. Local maps use orthographic VSG views. Newly explored tiles update the CPU atlas. Preview textures identify isolated scenes. A CPU camera supplies projection and view for picking.
- **Still open.** The NIF loader creates OSG geometry, state sets and images. Scene updates still visit OSG nodes for animation, skeletons, morphs, particles and transforms. Materials, terrain bounds, picking, preview links and some UI textures still consume these types. A source inventory covering C++ includes and namespace uses found 250 files under apps/numidium, 323 under components and 56 under apps/opencs. These counts include math and forward declarations. They do not count active rendering paths.

### 21–23. Dependencies, validation and editor

- Keep the editor build working during the migration. Direct GL, Qt OpenGL, osgGA and osgViewer build dependencies belong to the editor. Verify client imports separately from packaged DLLs. A library loaded for CPU scene data can still pull in OpenGL indirectly.
- For full removal, replace the OSG output of `components/nifosg` and `components/resource` with owned mesh, material, image and animation data. Compare extracted transforms, bone palettes, morphs, particles, bounds and hits on both games. Move shared consumers and tools to those data types before removing OSG libraries and readers.
- The Construction Set still uses osgQt and OSG views. It needs a Vulkan Qt viewport, offscreen previews, picking, selection and editing overlays. Verify object placement, terrain editing, selection and playtesting before removing osgQt, Qt OpenGL and the remaining OSG discovery and deployment rules.

### Local retirement verification

- Linker inspection of the Windows client found Vulkan and five OSG DLLs (osg, osgUtil, osgDB, osgAnimation and osgParticle). There was no direct OpenGL, osgViewer, osgGA or osgShadow import. The osg library still imports OPENGL32. The editor still imports osgViewer, osgGA and Qt6OpenGLWidgets. The MSVC CTest checks direct client imports only. The preserved reference binary fails this check as intended.
- The Windows desktop package passed the window, configuration migration and server startup tests. Both title and scene checks, preview, equipment and pause passed. During a concurrent build one Morrowind run showed an additional loading panel. An isolated rerun passed new game and resume. The extra panel under load remains a timing risk.
- A separate client directory at `ai-tests/vsg/native23` omits resources/shaders. In that directory the Imperial Prison reached stage 20, saved and restored. See `ai-tests/opening-4yp3qmh6`. The actor visibility test found 18,618 changed actor pixels. Preview and equipment passed. The Morrowind exterior test logged 13 terrain updates, 110 peak chunks, 17 distinct views and six travel moves including midnight. See `ai-tests/vsg-exterior-mg9_l9_n`.
- The editor was built. Interactive editing and playtesting have not been verified. No other OS or GPU was in scope.

The final shared preset build succeeded. All 23 CTest cases passed. The five small MSVC tools now build their own precompiled headers to avoid stale debug data when components changes. The shader-free session checks in `ai-tests/renderer-sessions-6ow04pqh` passed Morrowind exploration and resume plus Oblivion shared play with one submission in flight.

### Comparison after the client cutover

One run on the local RTX 3080, at matching camera transforms. Each pair gives OpenGL first and Vulkan second. The reference is the preserved stage 14 executable. See `ai-tests/renderer-comparison-eebls0ag/comparison.json` and its sibling capture folders. This is a spot check. Actor positions and weather can differ between captures.

| Scene | Effects | Median ms | p95 ms | GPU ms | Peak resident MiB | RGB mean absolute error |
|---|---|---|---|---|---|---|
| Balmora guild | Off | 3.23 / 3.05 | 4.50 / 4.76 | 1.04 / 0.36 | 871 / 961 | 3.12 |
| Balmora guild | On | 2.50 / 2.61 | 3.11 / 3.27 | 1.02 / 0.37 | 886 / 966 | 3.05 |
| Seyda Neen | Off | 3.81 / 5.53 | 7.25 / 9.50 | 1.76 / 1.23 | 1125 / 1369 | 9.27 |
| Seyda Neen | On | 5.48 / 5.51 | 9.35 / 8.73 | 3.36 / 1.87 | 1138 / 1373 | 14.79 |

The exterior comparison still shows different distant fog, shadow strength and water reflections. Default outdoor frame time and memory remain higher under Vulkan. Measured GPU intervals were lower in all four pairs. Profile CPU scene extraction and draw preparation before attributing the remaining difference to a specific subsystem.

## Historical phases 10–14 review

These results refer to the previous dual-renderer desktop package.

### 10. Client presentation

- The Vulkan SDL window uses an event-only viewer adapter. Check for an unexpected current GL context during startup. Skip GL extension probing, incremental GL compilation and the OSG draw traversal. Collect MyGUI batches directly, including the loading phase.
- Render the world, first-person layer with its own projection and depth clear, previews and HUD with VSG. Use orthographic tile views for the local map. Copy explored tiles into the CPU atlas for persistence. Read back scene previews on demand for saves. These transfers do not require a second renderer.
- The GL backend remains available in the same executable. Test the build with NUMIDIUM_ENABLE_VSG disabled too. Tools and server do not need a Vulkan window.

### 11. Scene and simulation boundaries

- The shared frame extractor advances authored particle processors once on the simulation clock, tracks skeleton visibility and emits particle records. Mesh instances sample bone palettes, morph positions and transforms. The presentation side uploads changes and performs skinning on the GPU. Precise intersection queries can deform the current pose lazily.
- Terrain selection owns a page view independent of the GL cull traversal. Keep world state, controllers and animation on the update thread. No renderer change to Luau v2, server authority, network protocols or the save format.
- Still open before removing OSG from the client runtime are scene ownership, state sets, animation controllers, skeletons, particle processors, terrain drawable sources and intersection traversal. The shared adapter still uses OSG nodes and math. Replace these producers and consumers together with motion and picking comparisons before dropping their libraries.

### 12. GPU work

Reuse exact material bindings keyed by all shader values and texture identities. Group opaque indirect draws by pipeline and binding. Reuse the previous visibility output when the view and inputs permit. Keep transparent ordering intact. Merge adjacent UI runs with compatible state. Preserve independent visibility for the main, reflection, shadow and map views. The hierarchical occlusion path remains opt-in. Compare it against the normal path per GPU.

### 13. Concurrency and latency

Prepare unique NIF resources in separate slots with at most three background workers plus the caller. Synchronize shared caches and join before publishing the grid. Overlap VSG compilation with UI preparation and finish it before recording. Large first loads can still block at these joins. This does not move live scene traversal or game logic to worker threads.

The default permits two frames in flight. Set NUMIDIUM_VSG_LOW_LATENCY=1 to wait before processing input and limit this to one. NUMIDIUM_VSG_PROFILE=1 reports elapsed time from the start of input processing through presentation submission. This excludes time waiting for the next input poll, compositor delay and physical scanout.

### 14. Graphics options

The default uses native resolution without temporal filtering. In [Video], render scale accepts 0.5 through 1.0 and temporal antialiasing is an independent boolean. The scene uses the scaled target and the UI stays at output resolution. Temporal filtering reprojects the previous jittered scene color with depth rejection and neighborhood clamping. A graph rebuild or large camera jump discards history. Moving objects do not yet supply velocity vectors. Inspect disocclusion, thin geometry and fast actors in motion.

The water shader toggle now selects between animated source textures and the reflection and refraction path. Inspect fog, night sky, cloud cover, interior water, underwater transitions, first-person weapons, fractional shadow filtering and arbitrary post chains before declaring visual parity.

### Windows measurements

Windows RelWithDebInfo, RTX 3080, 1280 × 720. Two rounds with reversed launch order, seed 42 and 300 measured intervals per scene and renderer per round. Each entry averages the two per-run statistics. These measurements use the final local desktop install with full-resolution rendering and temporal filtering off. Each pair lists OpenGL first and Vulkan second. Process CPU sums work across threads. GPU query scopes differ between renderers. Use the interval columns for perceived performance.

| Scene | Effects | Median ms | p95 ms | GPU ms | CPU ms | Peak MiB | Mean absolute RGB error / 255 |
| --- | --- | ---: | ---: | ---: | ---: | ---: | ---: |
| Guild | Off | 2.38 / 2.78 | 3.63 / 4.05 | 0.69 / 0.28 | 4.24 / 3.23 | 884 / 964 | 2.45 |
| Guild | On | 2.55 / 2.13 | 3.55 / 2.80 | 1.05 / 0.41 | 4.22 / 2.42 | 887 / 972 | 2.94 |
| Seyda Neen | Off | 3.96 / 4.89 | 7.85 / 9.10 | 1.71 / 1.18 | 13.39 / 12.24 | 1134 / 1490 | 9.32 |
| Seyda Neen | On | 5.94 / 5.39 | 9.70 / 8.86 | 3.71 / 1.56 | 18.91 / 14.30 | 1135 / 1496 | 15.98 |

Vulkan won both guild effects runs. The outdoor effects results changed order between rounds (6.42 / 5.04 ms and 5.46 / 5.75 ms), as did the default guild results. Both default scenes favor GL on average. Vulkan used 356–361 MiB more process memory outdoors. One of 4,800 measured intervals exceeded 16.67 ms. The largest color differences are outdoors. The sky, fog, lighting and actor positions differ in the paired previews.

The last OpenGL outdoor effects trial reported 300 intervals in 77 ms and failed to create a preview with SaveGameDenied. The cause is undetermined. Discarded that pair and reran both renderers in the same order with fresh profiles. The incomplete attempt remains in `ai-tests/renderer-comparison-_wln8w_f/2-effects`. The replacement lives in `2-effects-final`. Use `comparison-with-retry.json` in the same run directory for all eight valid pairs.

### Verification and follow-up

- The Windows build passed all 22 CTest cases. The disposable desktop package passed window selection, resize, unsupported-driver recovery, command-line overrides and dedicated server startup. The Vulkan client completed the Imperial Prison opening through stage 20, saved and restored. The packaged title sequence, scene, pause, character preview, equipment and single-player resume checks passed with the shared animation adapter.
- In the hierarchical visibility check, 855 guild placements used 321 indirect batches. Seyda Neen used 513 batches for 3,045 placements. The scenes reported 130 and 187 distinct material sets respectively. Both rendered with effects, 960 × 540 world targets and 1280 × 720 output. In the prison, removing and restoring the test actor changed the skin count from 38 to 33 and back to 38.
- The midnight travel check advanced the server clock, loaded seven parts from the night mesh, produced rain and crossed six cells including an indoor visit and a return outside. It reached 110 terrain chunks. The captured view contains clouds and tree cover. Use an unobstructed camera for visual sign-off. The separate Addamasartus check selected 128 × 128 animated textures with shader water off, and a 512-pixel reflection and 1024-pixel shadow pass with effects enabled. This verifies pass selection. Check the waterline in person.
- Both orders of OpenGL and Vulkan passed Morrowind map saves and resume. The test now decodes the PNG in the persisted atlas and rejects a blank or unmasked result. Both orders produced an 18 × 18 explored region at the same coordinates within the 756 × 846 atlas. The Oblivion session test passed both host and guest combinations and two join and leave cycles. Short runs now report the actual number of input samples at shutdown. These runs overlapped compilation. Use an idle machine for latency comparisons.
- A separate Windows build with VSG disabled compiled the client and dedicated server. It rejected unsupported selections with a recovery message and accepted the OpenGL override. MSBuild warned about incremental build paths inside the temporary directory used by this test. Use `scripts/test_vsg_window.py --opengl-only --numidium <client>` with a separately configured `NUMIDIUM_ENABLE_VSG=OFF` build to test recovery from either saved Vulkan name. Keep the earlier descriptions of imports and the hidden context as historical records only. A search of the VSG sources still finds OSG types in 14 implementation or header files. Start with the source data held by the frame extractor, terrain page adapter and MyGUI texture handles before removing the viewer update and event adapters.

### Additional checks

Use the variables from the phase 9 commands. Keep fixture output in ai-tests.

```powershell
python -B scripts/test_render_baseline.py --numidium $client --data $tes3 --renderer vulkan --visibility hierarchical --effects --reconstruction
python -B scripts/test_render_baseline.py --numidium $client --data $tes3 --renderer vulkan --scene cave
python -B scripts/test_render_baseline.py --numidium $client --data $tes3 --renderer vulkan --scene cave --effects
python -B scripts/test_renderer_sessions.py --numidium $client --morrowind $tes3 --oblivion $tes4 --low-latency
python -B scripts/test_vsg_exteriors.py --numidium $client --data $tes3 --renderer vulkan --cycles 1 --night
```

## Phase 9 cutover review (historical)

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

Run from the repository root with `$tes3` and `$tes4` set to the two games' data directories. The session and comparison scripts use Pillow. The comparison also uses psutil. Neither is a runtime dependency. It produces `comparison.json`, process samples summarized in `process.json`, raw client logs, save previews and comparison strips under `ai-tests/`. Run benchmarks separately from other workloads.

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

### Phase 8 dependencies and parity checks (historical)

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
10. **OpenGL retirement in the Vulkan client, implemented.** Native presentation replaces the hidden context and framebuffer imports. Keep the GL reference and independent tools through the cutover checks.
11. **OSG runtime retirement, partial.** The shared adapters separate simulation snapshots and presentation. Live OSG producers, picking and CPU scene ownership still need replacement. See the remaining work above.
12. **GPU-driven rendering, Windows implementation tested.** Compare the indirect, skinning and occlusion paths on additional devices.
13. **Rendering concurrency, implemented with join points.** Worker preparation and compilation overlap other work. Keep profiling transitions and compare one versus two outstanding submissions.
14. **Advanced graphics, initial implementation tested.** Compare fog, lighting, water, shadows, temporal filtering and scaling in motion before changing defaults.

Gameplay work independent of rendering can continue alongside these phases. Do not introduce renderer-specific save, mod or network requirements.
