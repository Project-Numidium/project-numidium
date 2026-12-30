# Vulkan shaders and the F2 panel

## Player controls

Open a world and press F2. The panel requests a pause in private games. In multiplayer it captures local input while the simulation continues. The local presets are independent of characters, saves and servers.

- **Default** previews the game's original lighting and effect list. **Default → Apply** restores it across restarts without erasing custom slots. Morrowind retains exposure 1.10, skylight 0.48, sun scattering 0.65, ambient occlusion 0.55, contact shadows 0.28 and shadow softness 0.70. Both games initially have an empty custom chain.
- **Enhanced → Apply** opts into the game's new lighting. Each game defines its own frozen EnhancedLighting in its Luau startup module. Older profiles use neutral values for missing fields. Default stays selected on a fresh installation.
- **Lighting** controls sky light, scattering, indirect light, specular response, aerial perspective and low mist. **Shadows** controls ambient occlusion, contact shadows and shadow filtering. **Color** controls exposure, filmic response, contrast, saturation, warmth and shadow detail. **Glow** controls emission and HDR bloom. **Water** changes reflections, absorption, wave strength, reflection blur and underwater haze. **Detail** controls occlusion sampling, temporal AA, edge smoothing, sharpening and the environment blend when supplied by the game. **Effects** manages NFX passes and reloads.
- **Atmosphere** adjusts HDR sun glare, lens flare, eye adaptation and air scattering. **Clouds** controls shadows, lighting, coverage, density, base altitude and 3D quality. **Volumes** controls fog, sun shafts and fog quality. Start from Enhanced when customizing. Turning off 3D clouds restores the authored cloud textures. Set cloud shadows to zero as well to remove the procedural sky pass.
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
7. World and terrain shaders approximate indirect diffuse lighting with ambient-driven sky and ground hemispheres. This does not trace light transport. The optional GGX specular response uses the authored gloss and specular textures. Matte materials stay matte.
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

A separate live test moved the third-person camera sideways by two world units each frame. Comparing frames 125–129 in shaders-4hhcpj60 and shaders-55ap7kja, the same metric fell from 9.488 to 1.042 in a small reflection under the nearer arch (x 446–457, y 658–671 at 1920×1009). Camera positions matched. Waves continued to animate and capture timing varied, so this includes real motion. The water shader estimates the projected wave footprint analytically and softens unresolved slopes and highlights with reflection blur enabled.

In shaders-_x0d5rqm the same Autosave ran four five-second blocks without screenshot readback. Median GPU time was 1.745 ms on Default and 1.800 ms on Enhanced. This compares presets on the corrected build, so it does not isolate the cost of the fix.

## Atmosphere phases 15–19

15. **Sunlight and exposure.** A one-pixel GPU pass measures log luminance at 96 positions and visibility at 24 points across the projected solar disc, using reversed depth and HDR brightness. Separate response times control light and dark adaptation. The meter samples the resolved world before NFX and bloom. Lens effects and exposure apply just before tone mapping, leaving overlays unchanged.
16. **Air scattering.** Sky and distant surfaces use a common wavelength-dependent extinction approximation and directional scattering. Existing game fog still controls the visibility limit. The original colour path remains available with all new fields zero.
17. **Cloud light and shadows.** The sky, reflection camera and directional lighting share an angular map of premultiplied cloud radiance and opacity. Receivers project along the sun direction to an approximate middle height in the cloud layer. This is a soft shadow approximation. With 3D clouds off and shadows enabled, a 192-pixel procedural map supplies broad shadows independently of the authored textures.
18. **Volumetric fog and shafts.** A tiled view-space grid stores height-dependent density and sunlight through directional shadow cascades and cloud cover. The integration stops at scene depth or the water plane. Depth-weighted reconstruction runs before temporal AA. Low, Medium and High use 12, 20 and 28 quadratic depth slices with quarter, quarter and half linear integration resolution respectively. Geometry shafts depend on the enabled shadow maps and their range. Indoor point-light volumes belong to phase 25.
19. **Volumetric clouds.** A repeating 3D lattice drives a world-space cloud bank with self-shadowing, wind, erosion and temporal filtering. Low, Medium and High render the hemisphere at 416, 640 and 864 pixels per side using 12, 18 and 24 steps. Medium and High also have a thinner high-altitude layer. The system assumes a camera below the cloud bank. Morrowind Luau supplies weather transitions, dawn mist and storm tuning. Oblivion has an independent EnhancedLighting profile. Interiors skip the exterior passes.

### Verification

The 1920×1009 Balmora Autosave in shaders-9slotsay used the RTX 3080 with no screenshot readback or NFX during the four five-second blocks. These measurements compare presets in one run.

| Preset | Frames | Median GPU ms | p95 GPU ms | Median interval ms | p95 interval ms |
| --- | ---: | ---: | ---: | ---: | ---: |
| Default | 865 | 1.808 | 2.344 | 5.946 | 9.952 |
| Enhanced | 853 | 1.971 | 2.383 | 5.927 | 10.093 |

The paused stability run in shaders-by21fuf8 measured p99 channel range 3 in both games. The mean absolute frame-to-frame green-channel change at the distant bridge was 0.109 and at sunlit water 0.467. The cross-game F2 run in shaders-qgw7lrbb exercised custom quality levels, saved presets, NFX editing and restoration. The FPSTest and Imperial Prison captures in shaders-51f6dueb exercised switching back to Default, including animated water. A separate paused camera in shaders-ck0yroyd faced the low sun and compared each contribution individually. The dense-cloud frame was a manual coverage override. Only a subset of weather conditions was visually inspected.

Both FPSTest perspective stress runs completed 60 switches without new first-person rigs. The first run (streaming-tyb6zozn) recorded a single 32.88 ms interval with 21.19 ms spent compiling two scene branches and 2.34 ms on the GPU. The repeat (streaming-oxdaw1t1) peaked at 16.55 ms with a 6.23 ms median and 10.48 ms p95. The client build, 31 preset tests, Luau type check and 13 export tests passed.

### Remaining proposed phases

20. Dynamic wetness and rain-dependent materials
21. Physically based material support and parallax
22. Foliage transmission, wind and vegetation shading
23. Screen-space reflections and reflection probes
24. Screen-space global illumination and indirect lighting
25. Dynamic local shadows and volumetric local lighting
26. Advanced weather, ashstorms, lightning and precipitation
27. Terrain detail and environmental material blending
28. Upscaling, adaptive quality and GPU optimization
29. Morrowind and Oblivion artistic tuning and verification
