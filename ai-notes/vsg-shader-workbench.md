# Vulkan shaders and the F2 panel

## Player controls

Open a world and press F2. The panel requests a pause in private games. In multiplayer it captures local input while the simulation continues. The local presets are independent of characters, saves and servers.

- **Default** previews the game's original lighting and effect list. **Default → Apply** restores it across restarts without erasing custom slots. Morrowind retains exposure 1.10, skylight 0.48, sun scattering 0.65, ambient occlusion 0.55, contact shadows 0.28 and shadow softness 0.70. Both games initially have an empty custom chain.
- **Enhanced → Apply** opts into the game's new lighting. Each game defines its own frozen EnhancedLighting in its Luau startup module. Older profiles use neutral values for missing fields. Default stays selected on a fresh installation.
- **Indirect → World bounce** controls [world-space diffuse lighting](oblivion-imperial-prison.md#directional-irradiance-and-exterior-lighting) for games that enable it. Oblivion defaults to Medium and selects High on Enhanced. Morrowind defaults to Off and selects Medium on Enhanced. Off disables this field independently of screen bounce and reflections.
- **Lighting** controls sky light, scattering, indirect light, specular response, aerial perspective and low mist. **Shadows** controls ambient occlusion, contact shadows and shadow filtering. **Color** controls exposure, filmic response, contrast, saturation, warmth and shadow detail. **Glow** controls emission and HDR bloom. **Water** changes reflections, absorption, wave strength, reflection blur and underwater haze. **Detail** controls occlusion sampling, temporal AA, edge smoothing, sharpening and the environment blend when supplied by the game. **Effects** manages NFX passes and reloads.
- **Atmosphere** adjusts HDR sun glare, lens flare, eye adaptation and air scattering. **Clouds** controls shadows, lighting, coverage, density, base altitude and 3D quality. **Volumes** controls fog, sun and moon shafts, and shared volume quality. **Scattering** controls local illumination and mist. Start from Enhanced when customizing. Turning off 3D clouds restores the authored cloud textures. Set cloud shadows to zero as well to remove the procedural sky pass.
- Choose **Custom 1**, **Custom 2** or **Custom 3** to edit a particular slot. Editing Default or Enhanced picks the first unused slot, or Custom 1 when all three are occupied. Apply replaces the selected slot. Switching slots discards unapplied edits.
- Drag a slider, use the arrow keys on a focused slider or select Reset. Compare toggles the game default while keeping the edit in memory. Revert returns to the last applied slot. Esc, F2 and Close discard unapplied changes.
- Under Effects use the arrows to choose a file. Enable or disable it and move it earlier or later within its stage. The frame and selected pass GPU times are completed Vulkan timestamp samples, when available. They exclude CPU compilation time. Per-pass times exclude shared preparation and final scaling work.
- The application saves the selected slot and per-slot data in the user profile's `shaders.yaml` under `config / nfx-v1 / <game ID>`. The legacy post-processing chain setting does not select these effects.

## Authoring an effect

Place trusted effects in a data directory under `shaders/effects/`. Start the game with the data directory enabled. A new file needs to enter the VFS index at startup. Edit an indexed loose file while the panel is open for automatic refresh once a second. Reload forces a source check even if the timestamp did not change. Compilation is synchronous. A failed edit reports its error and retains the last working program for that session.

An NFX v1 file contains a YAML header, a line containing three hyphens and the GLSL body of a function returning a vec3. The renderer owns the vertex stage, layout, descriptor bindings and output alpha. No external shader compiler executable is needed at runtime. The client links glslang through CMake.

```glsl
version: 1
name: Desaturate
author: Example
description: Mix the image with its luminance.
stage: display
divisor: 1
parameters:
  - { id: amount, label: Strength, min: 0, max: 1, default: 0.25, step: 0.01 }
---
float luma = dot(color, vec3(0.2126, 0.7152, 0.0722));
return mix(color, vec3(luma), amount);
```

- Use the optional header field `game: morrowind` or `game: oblivion` to restrict discovery to a game ID. Omit it for shared effects. The normalized VFS path is the stable ID. Do not rename paths or parameter IDs if saved profiles should continue to match.
- `stage: hdr` runs on scene colour before tonemapping. `stage: display` runs after the existing composite. The renderer provides `color`, `depth` (Vulkan reversed depth), `uv`, `pixelSize` (inverse source size), `time` (reference seconds), `sourceColor` and `sceneDepth` (samplers). Display passes operate in the window target's sampled colour space. First-person presentation and UI follow the chain.
- The previous pass supplies input colour. The renderer retains the scene depth through scaled passes. Divisors 1, 2 and 4 set the output size relative to the stage. The following pass samples that output at normalized coordinates. The final display output is upsampled when needed.
- Each file defines one pass with up to 16 named float controls. The file limit is 64 KiB and the header limit is 8 KiB. A chain supports eight unique passes, HDR before display. Keep parameter identifiers valid in GLSL. Preprocessor directives and custom layout declarations are unavailable. Treat shaders as code and install effects only from trusted sources.
- Bundled examples live in `files/data/shaders/effects`. Game startup modules own `LightingProfile`, the optional ordered `DefaultEffects` array of shader passes, and `ShaderTheme()`. UI and persistence policy live in Luau v2. Only application scripts get ShaderService. The engine exposes a validated chain and never accepts server-supplied shader source.

## Verification

Run from the repository root against the RelWithDebInfo executable. Use an existing private profile and its world UUID. The scripts copy the world and all settings used in the run into isolated profiles under `ai-tests/`. Captures and frame timing use separate runs.

```powershell
$client = 'build/msvc2026-x64/RelWithDebInfo/numidium.exe'
$worldArgs = @('--numidium', $client, '--profile', $profile, '--world', $world, '--snapshot', 'FPSTest')
python -B scripts/test_vsg_streaming.py @worldArgs --capture-views
python -B scripts/test_vsg_streaming.py @worldArgs --check-perspective --seconds 13
python -B scripts/test_vsg_shaders.py @worldArgs --benchmark
python -B scripts/test_vsg_shaders.py @worldArgs --benchmark --enhanced
python -B scripts/test_vsg_shaders.py @worldArgs --capture
python -B scripts/test_vsg_shaders.py @worldArgs --capture --animated-water
python -B scripts/test_vsg_streaming.py @worldArgs --enhanced --check-perspective --seconds 13
python -B scripts/test_vsg_streaming.py --numidium $client --profile $profile --world $world --snapshot Autosave --enhanced --check-water-crossing --seconds 19
python -B scripts/test_vsg_shaders.py @worldArgs --oblivion 'C:/Steam/steamapps/common/Oblivion/Data'
```

The shader check opens the real panel in the copied application scripts, exercises ordering and validation, enables the two sample effects and a reduced-resolution fixture, edits and repairs the fixture while the game runs, restarts the executable, verifies saved settings and restores Default.

## Baseline checks on FPSTest

The five before and after captures used the same scripted angles at 1920x1009. Sampling every eighth pixel along each axis gave mean absolute differences of 0.56, 3.35, 0.64, 0.39 and 2.45 levels per channel on the 0-255 scale. The sky and animated scene vary between captures. Default kept HDR and the original game profile with zero NFX passes.

In the 60-switch stress check, median frame interval went from 7.04 to 15.97 ms and median GPU time from 2.12 to 3.03 ms. The latter run saw high competing load. GPU use was still over 50% with Numidium closed. A repeat had a 16.62 ms median interval, 2.58 ms median GPU time and a 38.58 ms peak in local simulation. Both runs passed the checks for all 60 camera switches, skeleton reuse and stable terrain and frame graphs. These runs cannot isolate the framework's overhead. The stationary comparison samples both modes within a single launch.

The stationary RTX 3080 benchmark used four five-second blocks in Default, effects, effects, Default order. Each block discarded its first two seconds. The median GPU frame was 1.806 ms for Default and 1.854 ms with both samples enabled. The individual median GPU timestamps were 0.032 ms for Color balance and 0.013 ms for Vignette. Median presentation intervals varied in the opposite direction (10.418 vs 9.267 ms), so these measurements do not establish an FPS improvement. The estimates cover these two simple effects, not arbitrary custom shaders or the cost of toggling the graph.

## Phases 6–9

6. The final composite applies exposure and white balance, then blends between the existing highlight shoulder and a log-domain filmic response. Contrast pivots around 18% grey. Saturation works in linear light before the display transfer. HUD, menus and the first-person overlay retain their original colours.
7. The ambient term approximates sky and ground hemispheres. Games can add the separate world-space field described above. The optional GGX specular response uses the authored gloss and specular textures. Matte materials stay matte.
8. A shared angular scattering function shades the sky, thin cloud edges, reflections and distant geometry. Low mist integrates an exponential density along the view ray relative to the authored fog range. Exterior atmosphere fades with weather and is disabled underwater and in enclosed interiors.
9. HDR bloom extracts bright linear colours using a soft threshold, filters at half through sixteenth resolution and recombines at half resolution before tonemapping. It follows HDR NFX passes and precedes display NFX. Its seven colour targets have no depth attachments. At zero strength the renderer omits the graph entirely. Emission boost excludes vertex tints and environment maps. The old bloomlinear chain entry has been retired.

The capture command takes frames 85, 205 and 305 in Default, Enhanced and Default order. The enhanced benchmark uses the same ABBA schedule as the sample effects benchmark and does not include capture readback.

### Verification of Enhanced

Both games passed the F2 checks, including profile validation, custom passes alongside bloom, live shader reload, saving Enhanced, restoring it after restart and returning to Default with the custom slots intact. The FPSTest captures changed by 19.21 channel levels on average in Enhanced and 0.69 after restoring Default. In the Imperial Prison those values were 7.40 and 2.23. These are sampled differences against the first Default frame on a 0–255 scale. Animation continues between frames.

Two ABBA runs used the RTX 3080 at 1920x1009 with the F2 panel closed, water reflections, three shadow cascades, HDR and no custom passes. All times below are milliseconds.

| Run | Profile | Frames | Mean GPU | Median GPU | p95 GPU | Median frame interval |
| --- | --- | ---: | ---: | ---: | ---: | ---: |
| 1 | Default | 356 | 2.544 | 2.493 | 3.348 | 16.572 |
| 1 | Enhanced | 372 | 2.859 | 3.229 | 3.563 | 15.961 |
| 2 | Default | 387 | 2.512 | 2.259 | 3.352 | 15.284 |
| 2 | Enhanced | 368 | 2.944 | 3.245 | 3.698 | 16.236 |

GPU utilization sampled at 66% with Numidium closed between runs. The two runs added 0.315 and 0.432 ms of mean GPU time. The opposing changes in frame intervals and the competing load preclude a reliable estimate of standalone FPS. These samples exclude preset-switch costs.

The Guild of Mages and Seyda Neen checks also ran Enhanced with 75% render scale, temporal reconstruction, shadow maps and the exterior atmosphere test settings. The latter included water reflections and the lower-resolution sky colour target. The Seyda Neen run recorded a 200 ms final interval at frame capture. Repeating with --no-frame-capture gave a median of 16.54 ms, p95 of 20.51 ms and maximum of 26.28 ms.

## Phases 10–14

10. **Occlusion and shadows.** Positive AO radius enables paired horizon searches along two to six screen-space axes. Each ray retains the largest nearby elevation. Zero radius uses the original eight samples. Positive contact reach uses eight depth tests with a footprint-dependent bias. Directional shadows estimate separation from four receiver-corrected depths, then adjust the cubic filter in each cascade. Penumbra controls the influence of that estimate. Contact shadows require exterior shadow maps. Screen-space effects cannot see blockers outside the view.
11. **Temporal AA and reconstruction.** A positive temporal strength uses an eight-position jitter sequence. The renderer reconstructs the current scene at stable pixel centres after water, foreground transparency and contact shading. History and mirror cameras exclude the raster jitter. The filter preserves stationary edge coverage, clips history to neighbourhood variance and rejects depth discontinuities during motion. Custom effects, bloom, hands and UI stay outside the history. History resets on graph rebuilds, large camera moves, abrupt rotations, projection changes and transitions through water. The temporal path uses camera and depth reprojection. Independently animated objects have no per-object motion vectors, so fast movement can still leave short trails. Scaled rendering uses a five-sample cubic reconstruction in the temporal path. Edge smoothing and bounded sharpening run after water and HDR effects, before bloom composition, grading, display effects, hands and UI. Zero temporal strength follows the existing video settings.
12. **Water.** Auto restores the configured water material and reflection settings. Sky, Land, World, FX and All select shader water with progressively more geometry in reflections, without writing video settings. Shader water uses path-length absorption and ambient and sun lighting for deep water. The reflection filter widens at grazing angles. The surface crop includes its extra texels. Submerged views use wavelength-dependent attenuation and directional haze up to the nearer of world geometry and the exit surface.
13. **Morrowind environments.** The weather controller blends modifiers for the ten authored weather types using the same progress as weather presentation. Local time smoothly adds a night adjustment. Enclosed interiors have a separate warm fill. Unknown weather IDs use neutral modifiers. LightingService:SetEnvironment accepts generic multipliers and a temperature offset. GetProfile returns the editable base, and GetResolvedProfile includes current environment influence. Default has zero environment blend. Morrowind Enhanced uses full influence. Only the base is saved.
14. **Oblivion interiors.** Oblivion's startup module owns both profiles. The Imperial Prison uses a smaller AO radius, four sampling axes, lighter occlusion, more shadow lift and restrained bloom in Enhanced. Oblivion supplies no Morrowind weather policy. Entering a world clears transient environment values before game presentation starts. Both games keep the same three custom slot IDs and unmodified Default profiles.

### Verification of phases 10–14

The FPSTest and Imperial Prison captures in shaders-cchyl79g compare Default, Enhanced and restored Default. Mean absolute channel changes versus the first frame were 20.84 and 0.58 in Balmora and 8.07 and 1.01 in the prison. These include world animation. The animated-water test in shaders-sx53a9ax switched the reflection target from disabled to 512 pixels and back to disabled. Both games passed live NFX editing, preset persistence, validation and restoration checks in shaders-kbo39n0d.

The 19-second Pelagiad Autosave test in streaming-zzymu16v crossed into water, activated five cells and saw no frame graph rebuild after warm-up. Median frame interval was 8.20 ms, p95 was 13.73 ms and maximum was 25.51 ms. The Guild of Mages and Seyda Neen checks used 960x540 internal rendering and 1280x720 output with Enhanced and temporal reconstruction.

The RTX 3080 FPSTest comparison in shaders-2di_zvc4 used four five-second blocks, Default, Enhanced, Enhanced, Default. It discarded the first two seconds of each block. The 1920x1009 world had no custom NFX chain. Measurements exclude graph changes and screenshot readback.

| Preset | Frames | Median GPU ms | Mean GPU ms | p95 GPU ms | Median interval ms | p95 interval ms |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| Default | 798 | 1.745 | 1.862 | 2.241 | 6.419 | 10.261 |
| Enhanced | 811 | 1.981 | 2.085 | 2.414 | 6.221 | 10.289 |

The median GPU difference was 0.236 ms. The results do not establish an FPS gain. Background load can vary, so compare presets within the same launch. The perspective stress test in streaming-vx_vzguh completed 60 switches, created no additional first-person rigs and measured a 7.18 ms median interval. The scaled Seyda Neen capture run recorded a 200 ms final interval coincident with screenshot readback. Without capture, render-baseline-9pvba1c7 measured 7.02 ms median, 10.67 ms p95 and 15.72 ms maximum.

The client build and 31 preset tests passed. Luau type checking and all 13 export tests passed. The weather checks exercised the modifier values and transition math, with visual inspection limited to the captured weather and interiors. No other GPU or operating system was tested.

### Balmora bridge and reflection stability

Use `scripts/test_vsg_shaders.py --stability` with the usual client, profile, world and snapshot arguments or the Oblivion Data directory. Choose a stationary view with high-contrast edges. The test pauses simulation in a disposable profile, selects Enhanced and samples RGB channels on a six-pixel grid across ten consecutive frames. It fails if the 99th percentile of each channel's range over time exceeds 8 levels out of 255. The original Balmora Autosave measured 17. The corrected build measured 2 in Balmora and 3 in the Imperial Prison.

The original stationary capture in shaders-z1i1bs6d became identical across frames when only profile temporal AA was disabled. With it enabled, the mean absolute change between adjacent frames in the green channel fell from 1.316 to 0.106 over the distant bridge and from 7.666 to 0.562 over sunlit water in shaders-_6ib6fxt. These are comparisons of the same view with the world paused.

Use the same `--stability` check with `--snapshot FlickeringEvenWhenPaused` for low sunlight behind the Balmora ridge. In the original capture, sparse sky-depth taps projected repeated tree silhouettes across the wall even without temporal AA. The eight-frame jitter sequence moved those taps and the shared cloud and sunlight samples. The renderer now uses stable cloud and volume midpoints, filters silhouette coverage into the first volume slice and integrates that coverage toward the sun. Temporal AA stays enabled.

At 1920×1009 the paused Enhanced p99 channel range dropped from 12 to 2 (shaders-e2t2srs7 and shaders-c3rw1t9j). A separate comparison using the copied Custom 2 preferences dropped from 11 to 2 on a five-pixel sampling grid (shaders-vc7ujg2h and shaders-xt3b3yt9). Default measured zero in both runs. The standard Autosave and Imperial Prison checks measured 1 and 3 respectively (shaders-zsivcdkg).

For Bands, walk straight from the save toward the road bend with Custom 2. Watch the diagonal breaks at the foot of the right cliff. Compare frames 360 and 510 in shaders-l1vtphfj and shaders-tglayfwi. Turning off GroundMist isolated the effect. A single sample per camera depth slice could miss the thin layer or sample behind the hillside. The integration pass now averages density and sunlit density over the visible part of each slice, with more samples for deeper slices.

For a quality check, pause along the route and change only VolumeQuality from 2 to 4. At 1920×1009, sample every second pixel in the rectangle from (1050, 290) to (1880, 620) exclusive. The mean absolute red-channel difference between frames 625 and 725 fell from 2.15 to 0.68 out of 255 (shaders-enir_ic8 and shaders-tc8ly5tb). Each pair shares a camera position. The walks between builds vary slightly in timing. This checks agreement across quality settings separately from visual inspection in motion.

A separate live test moved the third-person camera sideways by two world units each frame. Comparing frames 125–129 in shaders-4hhcpj60 and shaders-55ap7kja, the same metric fell from 9.488 to 1.042 in a small reflection under the nearer arch (x 446–457, y 658–671 at 1920×1009). Camera positions matched. Waves continued to animate and capture timing varied, so this includes real motion. The water shader estimates the projected wave footprint analytically and softens unresolved slopes and highlights with reflection blur enabled.

In shaders-_x0d5rqm the same Autosave ran four five-second blocks without screenshot readback. Median GPU time was 1.745 ms on Default and 1.800 ms on Enhanced. This compares presets on the corrected build, so it does not isolate the cost of the fix.

## Atmosphere phases 15–19

15. **Sunlight and exposure.** A one-pixel GPU pass measures log luminance at 96 positions and visibility at 24 points across the projected solar disc, using reversed depth and HDR brightness. Separate response times control light and dark adaptation. The meter samples the resolved world before NFX and bloom. Lens effects and exposure apply just before tone mapping, leaving overlays unchanged.
16. **Air scattering.** Sky and distant surfaces use a common wavelength-dependent extinction approximation and directional scattering. Existing game fog still controls the visibility limit. The original colour path remains available with all new fields zero.
17. **Cloud light and shadows.** The sky, reflection camera and directional lighting share an angular map of premultiplied cloud radiance and opacity. Receivers project along the sun direction to an approximate middle height in the cloud layer. This is a soft shadow approximation. With 3D clouds off and shadows enabled, a 192-pixel procedural map supplies broad shadows independently of the authored textures.
18. **Volumetric fog and shafts.** A tiled view-space grid stores height-dependent density and sunlight through directional shadow cascades and cloud cover. The integration stops at scene depth or the water plane. Depth-weighted reconstruction runs before temporal AA. Low, Medium and High use 12, 20 and 28 quadratic depth slices with quarter, quarter and half linear integration resolution respectively. Geometry shafts depend on the enabled shadow maps and their range. Indoor light scattering is covered in phases 33–40.
19. **Volumetric clouds.** A repeating 3D lattice drives a world-space cloud bank with self-shadowing, wind, erosion and temporal filtering. Low, Medium and High render the hemisphere at 416, 640 and 864 pixels per side using 12, 18 and 24 steps. Medium and High also have a thinner high-altitude layer. The system assumes a camera below the cloud bank. Morrowind Luau supplies weather transitions, dawn mist and storm tuning. Oblivion has an independent EnhancedLighting profile. Interiors skip the exterior passes.

### Verification

The 1920×1009 Balmora Autosave in shaders-9slotsay used the RTX 3080 with no screenshot readback or NFX during the four five-second blocks. These measurements compare presets in one run.

| Preset | Frames | Median GPU ms | p95 GPU ms | Median interval ms | p95 interval ms |
| --- | ---: | ---: | ---: | ---: | ---: |
| Default | 865 | 1.808 | 2.344 | 5.946 | 9.952 |
| Enhanced | 853 | 1.971 | 2.383 | 5.927 | 10.093 |

The paused stability run in shaders-by21fuf8 measured p99 channel range 3 in both games. The mean absolute frame-to-frame green-channel change at the distant bridge was 0.109 and at sunlit water 0.467. The cross-game F2 run in shaders-qgw7lrbb exercised custom quality levels, saved presets, NFX editing and restoration. The FPSTest and Imperial Prison captures in shaders-51f6dueb exercised switching back to Default, including animated water. A separate paused camera in shaders-ck0yroyd faced the low sun and compared each contribution individually. The dense-cloud frame was a manual coverage override. Only a subset of weather conditions was visually inspected.

Both FPSTest perspective stress runs completed 60 switches without new first-person rigs. The first run (streaming-tyb6zozn) recorded a single 32.88 ms interval with 21.19 ms spent compiling two scene branches and 2.34 ms on the GPU. The repeat (streaming-oxdaw1t1) peaked at 16.55 ms with a 6.23 ms median and 10.48 ms p95. The client build, 31 preset tests, Luau type check and 13 export tests passed.

### Phases 20–24 · Materials and indirect light

F2 exposes Materials, Foliage and Indirect. Each game supplies its Enhanced settings and foliage path rules in its Luau v2 startup module. Default keeps the new strengths and trace quality at zero. Existing custom profiles that omit the controls use zero too. The new passes run in the client. No save, server simulation, or mod asset conversion is required.

20. **Rain and drying.** LightingEnvironment.SurfaceMoisture is an absolute input from 0 to 1. The resolved response is Wetness times SurfaceMoisture, independent of EnvironmentBlend. Morrowind interpolates between dry, rain (0.85) and thunderstorm (1), with 8 and 72 simulation-second time constants for soaking and drying. The initial weather sets the starting moisture. Ordinary interiors clear the response. While wet, an overhead reverse-depth pass shares the shadow array and one of eight cascade slots. At the eight-cascade limit, seven remain for sunlight. Near the camera, roofs shelter the ground. The test fades out at 3,000 world units. Patches of standing water favour flat, exposed terrain and models. This is a shading approximation with no fluid simulation. Oblivion can use the same inputs once its weather controller supplies them.

21. **Material authoring.** Place a linear RGBA DDS beside a stable base texture in the VFS. For example, textures/stone.dds takes textures/stone_ormh.dds. Red is occlusion (white is open), green is roughness, blue is metalness, alpha is height (white is high). MaterialResponse blends a GGX response with authored shading. Missing maps use dielectric reflectance and an estimate from gloss. Existing normal and glow textures still work. Parallax uses 8–16 height steps and refines the hit. It fades between 350 and 1,450 units. Cutouts, blends and animated base sequences avoid UV displacement. It does not alter silhouettes, depth or collision. The indexed path packs 24 groups of four images into the existing 96 sampler budget.

22. **Vegetation.** Before loading a world, LightingService:SetFoliagePatterns accepts up to 128 lowercase literal texture path substrings. Matched rigid surfaces and instanced groundcover receive wrap lighting, transmitted light and wind. Skinned and morphing actor surfaces do not use the texture heuristic. Existing groundcover motion remains available in Default. Moving foliage pages use the live caster group to avoid freezing their shadow in the static cache. The rules are approximate for mods that use unusual texture names.

23. **Reflections.** The opaque HDR pass supplies a reflectivity mask in alpha. A reduced-resolution ray march refines depth crossings and fades incomplete hits to a camera-local 64×64 octahedral probe. The probe accumulates visible radiance in world directions and fades unseen regions toward authored ambient with travel and time. A graph rebuild, water transition or large relocation invalidates history. It cannot see geometry that has never been on screen. Water retains its separate planar path.

24. **Indirect lighting.** Nearby depth and HDR colour supply one diffuse bounce. Hemisphere samples of the same probe supply broader irradiance. Four depth-weighted taps reconstruct the result before temporal filtering and tone mapping. TraceQuality 0 removes the probe and trace passes. Low, Medium and High use one quarter, one third and one half of the world buffer dimensions on each axis, with 12, 18 and 24 reflection steps. The diffuse pass now prefilters radiance into 20, 26 or 32 rows of area emitters and gathers within a radius of 2, 3 or 4 cells. Both games start Enhanced at Low. Reflections and bounce estimates depend on visible depth, so thin surfaces, disocclusions and screen edges can still lose detail.

### Materials verification

The isolated Balmora test in `scripts/test_vsg_shaders.py --materials` adds synthetic striped ORMH companions in a disposable profile. With a paused camera in Autosave, switching on parallax alone changed sampled display channels by a mean of 0.772 on a 0–255 scale. Applying full environmental moisture then changed them by 2.465 (shaders-i2iwm769). The stripes exercise the loader and are deliberately artificial. The test requires nearby Hlaalu meshes.

The ten-frame paused Enhanced check in shaders-odwratqo measured p99 channel ranges of 2 in Autosave and 4 in the Imperial Prison. The FPSTest and Imperial Prison captures in shaders-gov79tg8 changed by 32.685 and 15.777 respectively against Default. After switching back to Default, mean differences were 0.460 and 1.492 including live world motion. The FPSTest run started with animated water, enabled planar reflections in Enhanced and restored animated water. Both games released probe and trace passes on Default. The prison skipped the exterior rain pass.

The RTX 3080 comparison in shaders-lkuulxgr used the dry 1920×1009 Balmora Autosave. Each run used four five-second blocks in ABBA order and excluded the first two seconds per block, screenshots and custom NFX. This measures steady state and excludes preset-switch costs.

| Preset | Frames | Median GPU ms | p95 GPU ms | Median interval ms | p95 interval ms |
| --- | ---: | ---: | ---: | ---: | ---: |
| Default | 828 | 1.750 | 2.200 | 6.105 | 10.411 |
| Enhanced | 808 | 2.408 | 3.011 | 6.323 | 11.100 |

In shaders-zm2e8mx8 the same binary alternated Enhanced with the twelve new controls zeroed and Enhanced with those controls enabled. Median GPU time rose from 2.296 to 2.416 ms. GPU p95 rose from 2.923 to 3.036 ms. Median frame intervals were 6.191 and 6.559 ms. This comparison includes the same pipeline code on both sides. Neither measurement covers the cost of active rain, densely mapped assets, or High tracing.

The client built under RelWithDebInfo. All 31 CTest checks, the Luau type check and all 13 export checks passed. Both games passed the F2, custom NFX, validation, save and restart checks in shaders-fjea6_he. In vsg-exterior-ac8oyakz the Enhanced client followed six moves near Seyda Neen and through the Balmora Guild of Mages with synthetic weather input passed to the Luau moisture model. The rain pass stopped in the guild and resumed outdoors. The run recorded eight terrain updates and 17 distinct views. An earlier concurrent run (vsg-exterior-2z0cgo54) disconnected before the first move with “Invalid server message”. The isolated repeat passed. The cause of the disconnect is unknown.

### Minimap crash after a preset change

A graphics graph rebuild could omit idle minimap views from VSG compile-context discovery. After new scenery arrived, the next map tile tried to bind a missing view-specific pipeline. MapPass now suppresses only command recording. Discovery and incremental compilation can always see the map views. No tiles are redrawn while idle.

Use `scripts/test_vsg_streaming.py --check-map-recompile` with a Balmora exterior snapshot. The test waits to move until the graph has been rebuilt, then requests adjacent map tiles while streaming. The pre-fix client crashed with 0xc0000005 at the first tile after incremental scenery compilation (streaming-n_b6ar6k). The fixed client completed 21 subsequent requests in streaming-boqs08oc.

## Outdoor lighting in Enhanced, phases 25–32

F2 retains Default, Enhanced and the three user slots. Select Enhanced and Apply to use the new outdoor lighting. An existing custom slot retains its stored values. For a new variation, select Enhanced and edit a setting to start a copy. Compare previews Default.

25. Morrowind's Luau weather controller uses the replicated clock and weather transition. The sunrise and sunset windows come from the prepared weather record. Smooth overlapping ramps extend past the visible disc, with weaker coloration in storms. A client entering an interior replaces the outdoor weights. The server clock and weather policy are unchanged.
26. Low sunlight warms the direct light. The sky, distant haze and clouds share a linear-light gradient. The angular response concentrates warm color near the horizon toward the disc while retaining a cooler upper sky.
27. Night darkness primarily reduces ambient and directional lighting. Adaptation limit caps the meter before temporal smoothing. The renderer combines visible moon directions with their phase, elevation and fade to produce diffuse fill. Moonlight has no dedicated shadow maps.
28. Outdoor local lights retain their authored radii. A bounded central contribution strengthens the light on nearby surfaces, including wet terrain and water highlights. Emissive gain increases and bloom threshold falls at night. These controls do not spawn new light sources.
29. The existing shadow and cloud volume resolves distant silhouettes toward the projected sun in the reduced-resolution pass. Integration uses 11, 17 or 23 depth gathers per eligible ray on Low, Medium or High. The same depth-aware upsampling carries the result. Offscreen blockers beyond the shadow maps cannot contribute to this screen-space estimate.
30. Low sunlight illuminates thin cloud edges, darkens dense banks and extends clouds toward the horizon. High cloud quality adds a longer shadow sample through adjacent cloud banks.
31. The filmic path separates warm highlights from cool shadows and restores hue through the highlight shoulder around twilight. The UI is drawn after grading.
32. Enhanced keeps medium volume and low cloud quality for play. For photos, raise Volume quality under Volumes and 3D cloud quality under Clouds to High. The Day & night tab controls twilight strength, warmth, darkness, moonlight and local lights. Shaft contrast is under Volumes, cloud rim light under Clouds, adaptation limit under Atmosphere and color separation under Glow. Morrowind supplies the clock-driven environment. Oblivion retains independent interior defaults.

### Verification of phases 25–32

Use isolated Morrowind worlds with the shader test script. The standard run exercises environment weights, alternate sunrise times, weather blending, indoor reset, slider bounds, F2 layout and profile round trips. The same test can run with an Oblivion Data directory. The two games independently saved Enhanced and restored Default in shaders-ytqd90ni. The generated Luau declarations passed the usage check and 13 export tests. All 31 CTest cases passed.

The paused ten-frame stability check in shaders-5opwy_yx measured a 99th percentile channel range of 4 in both Morrowind Autosave and the Oblivion prison. The check fails above 8. An isolated clear-sky sweep facing west in FPSTest (shaders-idd13709) tracked the disc past the ridge. The additional silhouette effect uses visible depth, so thin foreground branches can also cast rays.

The Balmora FPSTest time sweep used Travel in a disposable world with the original view. These are sampled display luma values on a 0–255 scale, not physical luminance. The old run captured its frames before a test script timeout. The corrected harness completed the new run. Weather, animation and NPCs can vary slightly.

| Hour | Previous Enhanced | Updated Enhanced |
| --- | ---: | ---: |
| 06:42 | 91.3 | 71.6 |
| 12:00 | 124.7 | 124.8 |
| 18:54 | 92.0 | 69.4 |
| Midnight | 30.5 | 10.2 |
| Midnight lantern region | 129.9 | 128.9 |

The FPSTest RTX 3080 run used 1920×1009 and the same four five-second Default / Enhanced / Enhanced / Default blocks before and after the update. The first two seconds of each block were excluded. No screenshot capture or custom NFX was active during the benchmark.

| Build | Default GPU median | Enhanced GPU median | Enhanced GPU p95 |
| --- | ---: | ---: | ---: |
| Before, shaders-w78rb2pn | 2.047 ms | 2.651 ms | 3.192 ms |
| After, shaders-7n5sciv4 | 1.933 ms | 2.746 ms | 3.158 ms |

Treat the 0.095 ms median difference as a single comparison. Default also shifted by 0.114 ms. CPU frame times varied between runs. These numbers describe the saved view, not a GPU cost guarantee for arbitrary weather or high quality.

## Colored volumetric lighting, phases 33–40

33. A second view-aligned grid stores linear RGB in-scattering and extinction near the camera. Its depth distribution is independent of terrain view distance. Integration stops at opaque geometry or the water interface, and depth-weighted reconstruction runs before temporal AA. The original distant grid still handles sunlight and the horizon.
34. The renderer samples the existing light list for lamps, torches, carried lights and effects. Radius, power, color and animation come from the same frame as surface lighting. Integrating a finite light core over the depth interval reduces slice transitions. Negative lights do not emit.
35. Indoor haze and point lights work without an outdoor sky pass. Both games set their own Enhanced values in Luau. The Imperial Prison uses the existing 19 active lights and original window mesh. No first-party volumes or light placements were added.
36. Local visibility samples opaque scene depth between the froxel and emitter. Quality controls both the ray budget and nearby lights considered per sample. This is a screen-space estimate. Hidden, thin or offscreen blockers can leak light. It does not produce dynamic point-light shadow maps for surfaces.
37. Ground mist uses a cached 24 × 24 terrain height grid with 384 world units between samples. The renderer refreshes the exposed rows and columns when crossing a grid boundary. River mist integrates exponential density through each clipped segment above the water plane. Wind moves a world-space pattern. Luau blends Morrowind weather and time-of-day responses. The client API LightingService:SetLightVolumes accepts up to eight mod-supplied world-space capsules with linear RGB, radius and density. Matching endpoints give a sphere. Pass nil to clear them and refresh on cell changes. Profile switches preserve the placements.
38. Moon scattering responds to the visible lunar direction and phase, weather and mist. Interior rays test for high radiance at an occluder in the direction of an existing local light. Bright openings can transmit that source through an otherwise opaque wall. Static rays authored in the original game assets remain present.
39. Underwater sunlight follows a refracted direction to the water plane. A moving surface focus pattern, sun visibility, available shadow cascades and wavelength-dependent attenuation modulate the result. The wave focus is an approximation. Reaching the water plane ends the integration.
40. F2 → Volumes → Volume quality switches both grids off or selects 12, 20, 28 or 36 slices at Low, Med, High or Ultra. Enhanced uses Med and Default uses Off. Scattering controls local lights, occlusion, indoor haze, ground mist and mod volumes. Water mist now has its own Mist tab. Anisotropy is under Atmosphere, moon shafts under Volumes and underwater rays under Water. The two upper tiers integrate at half resolution on each axis, the others at quarter. No game-specific controls run in the renderer.

### Verification of phases 33–40

- The RelWithDebInfo build, 31 CTest entries, 13 declaration export tests and Luau language server check passed. The isolated F2 test opened the new controls, applied edits, restarted and restored both games (shaders-k82xyuiu).
- The --volumes run (shaders-jorpkv0o) used paused views at fixed exposure. Local light increased the 99th percentile channel difference by 5 in Lanterns and 13 in ImperialDungeon01. Disabling occlusion increased the 99.9th percentile difference by 5 and 7. The prison ran with no cloud or solar volume pass.
- The ten-frame stationary test (shaders-i47_yvky) measured p99 range 2 for Autosave and 3 for the prison. WaterEdge (shaders-1d10sfme) reported 59.17 along the screen edge and 59.13 on the adjacent wall. A clear-weather midnight comparison at FPSTest used frames 195, 325 and 440 of shaders-02w2k40e for previous Enhanced, Med and Ultra.
- Same-build FPSTest comparisons on the RTX 3080 at 1920×1009 used four five-second ABBA blocks. Only the new local media were disabled in A. Median GPU time changed from 5.260 to 5.040 ms in shaders-3jyri5vh and 4.806 to 5.420 ms in shaders-ua2vx076. The repeat had no other Numidium test window open. Its GPU p95 changed from 5.929 to 6.026 ms. Timing variation limits the precision of the estimate.

- The Seyda Neen underwater check (shaders-01x_mmbt) placed the camera around 270 units below the surface in open water at noon. With the scene paused, frames 195 and 325 isolate UnderwaterShafts off and on at Med. Frame 440 uses Ultra. The original Lanterns artifact regression (shaders-09d3933o) passed with edge and band scores 0.031 and 0.115.

### WaterEdge mist correction

Ground fog used to project each sample downward by 85 units and read scene depth there. This stamped a second copy of the far walkway, stairs and passing actors into the air. Terrain now seeds ground mist and scene depth clips the visible ray. The terrain approximation excludes raised floors and bridges. River mist previously sampled only slice centres and could miss most of the layer at the water interface. The corrected integration uses a 68-unit scale height and a cooler nighttime fill. Morrowind increases the water mist response around dusk and at night in weather_lighting.lua.

- Run scripts/test_vsg_shaders.py with --mist and a Morrowind profile and world containing WaterEdge. The test fixes camera pitch, pauses the scene and isolates ground and river mist separately. The p95 displaced rim score fell from 13.67 to 1.50 in the matched captures shaders-oia83wli and shaders-3md_xguk. The fixed-exposure test shaders-vffdmd1r measured 1.33 and a 28.29 level lift over water.
- The existing --water-edge check passed in shaders-i7ye2694. The edge, nearby reflected wall and sky measured 72.75, 72.77 and 88.82. Stationary p99 ranges were 5 for WaterEdge and 3 for the prison in shaders-lt40w0le. The 31 CTest entries passed.
- Midnight FPSTest comparisons use shaders-02w2k40e and shaders-nh8ztzmi, frame 325. Unpaused FPSTest frames 400 and 520 of shaders-go4zt1nt show a walking actor crossing the terrace.

### Rising water mist

F2 → Mist groups Water mist (RiverMist) with MistHeight, MistTurbulence, MistDispersion, MistSpeed and MistCoverage. All five use the 0–1 range and accept LightingEnvironment multipliers. An omitted height or zero height preserves the original low mist. Zero speed freezes the advected field. Volume quality must be enabled. Default remains off. The Enhanced values are independent in each game. Morrowind's weather_lighting.lua blends dawn, daylight, dusk, darkness and wet weather.

The reduced-resolution integration pass samples the cloud noise lattice in world space. Clipping the interval against the water and the plume ceiling bounds the work. The horizontal wind and vertical rise integrate on the simulation clock. The density is procedural and does not simulate fluid interactions.

- WaterEdge --mist (shaders-_h4n7myz) compares the full effect to ground mist off, river mist off and height zero. The displaced rim measured 1.50, the water lift 20.18 and the standard deviation of the difference along the bank 3.92. The existing reflection check passed. Stationary p99 ranges stayed at 5 for WaterEdge and 3 for the prison (shaders-tiqijx5y).
- The dawn comparison uses frames 195 and 325 from shaders-0a5vhnjd. Midnight FPSTest uses shaders-nh8ztzmi and shaders-0b0jkq1k at frame 325. Unpaused movement uses shaders-3i36fb2l. Both F2 panels and restarts passed in shaders-v__zupvo.
- At 1920×1080 on the RTX 3080, WaterEdge shaders-f0s5t25l alternated height zero and Enhanced in four five-second ABBA blocks with two seconds of settling per block. Median GPU time was 2.809 and 2.822 ms, p95 was 2.853 and 2.865 ms. The difference is small relative to typical run variation. At 1920×1009 the sign reversed (2.743 vs 2.703 ms).

### Placed spotlights and hanging lanterns

- Morrowind Enhanced applies six fixed hanging lantern models from `morrowind/lanterns.lua`. Their beam points down the local Z axis with 25° and 55° half-angles, 2.7× linear power and 7.5% spill. The street light uses the housing center. The others use their mesh attachment positions. No extra world references or lights are spawned.
- F2 → Scattering → Spotlights blends between original points and the shaped emitters. F2 → Detail → Spot shadows allows zero to two nearby shadow maps. Enhanced requests one. These require engine shadows, object shadows, a free depth layer and the indoor shadow setting when indoors. Default, older custom profiles without these fields and Oblivion start at zero.
- Client Luau v2 can call `LightingService:SetLightOverrides(rules)` to replace the current array or pass nil to clear it. To extend the game rules, clone `Game.LightOverrides or {}` and submit the combined list. A record rule takes precedence over its model. A Point rule exempts a record. Local offsets and directions follow placement scale and rotation. Rules persist for the client session across profile changes and in-game reloads until replaced or cleared. World-specific volumes and weather reset on leaving the world. This only affects presentation.
- `scripts/test_vsg_shaders.py --spotlights` takes the same client, profile and world arguments as the shader smoke test. It loads an isolated FPSTest copy at midnight, pauses the world, checks the wall and steps against the same view with point lights, isolates the shadow map, reloads the same snapshot in-game with Enhanced applied, checks that the cone and shadow return and verifies restored Default with the rules registered and cleared. The fading HUD location label is excluded.
- Balmora matched 39 fixtures. The 1920×1009 regression measured mean red channel changes of −60.34 above the nearest lantern and +26.55 on the steps. With object shadows enabled the p99 decrease around the doorway was 47 levels. First-person hands use the existing separate unshadowed view.

### Unscheduled ideas

Omnidirectional local shadow maps, storms and precipitation, terrain material blending and adaptive quality remain separate proposals.
