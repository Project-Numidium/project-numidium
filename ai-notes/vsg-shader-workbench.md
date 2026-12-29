# Vulkan shaders and the F2 panel

## Player controls

Open a world and press F2. The panel requests a pause in private games. In multiplayer it captures local input while the simulation continues. The local presets are independent of characters, saves and servers.

- **Default** previews the game's original lighting and effect list. **Default â†’ Apply** restores it across restarts without erasing custom slots. Morrowind retains exposure 1.10, skylight 0.48, sun scattering 0.65, ambient occlusion 0.55, contact shadows 0.28 and shadow softness 0.70. Both games initially have an empty custom chain.
- Choose **Custom 1**, **Custom 2** or **Custom 3** to edit a particular slot. Editing Default picks the first unused slot, or Custom 1 when all three are occupied. Apply replaces the selected slot. Switching slots discards unapplied edits.
- Drag a slider, use the arrow keys on a focused slider or select Reset. Compare toggles the game default while keeping the edit in memory. Revert returns to the last applied slot. Esc, F2 and Close discard unapplied changes.
- Under Custom effects use the arrows to choose a file. Enable or disable it and move it earlier or later within its stage. The frame and selected pass GPU times are completed Vulkan timestamp samples, when available. They exclude CPU compilation time. Per-pass times exclude shared preparation and final scaling work.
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
python -B scripts/test_vsg_shaders.py @worldArgs --oblivion 'C:/Steam/steamapps/common/Oblivion/Data'
```

The shader check opens the real panel in the copied application scripts, exercises ordering and validation, enables the two sample effects and a reduced-resolution fixture, edits and repairs the fixture while the game runs, restarts the executable, verifies saved settings and restores Default.

## Baseline checks on FPSTest

The five before and after captures used the same scripted angles at 1920×1009. Sampling every eighth pixel along each axis gave mean absolute differences of 0.56, 3.35, 0.64, 0.39 and 2.45 levels per channel on the 0–255 scale. The sky and animated scene vary between captures. Default kept HDR and the original game profile with zero NFX passes.

In the 60-switch stress check, median frame interval went from 7.04 to 15.97 ms and median GPU time from 2.12 to 3.03 ms. The latter run saw high competing load. GPU use was still over 50% with Numidium closed. A repeat had a 16.62 ms median interval, 2.58 ms median GPU time and a 38.58 ms peak in local simulation. Both runs passed the checks for all 60 camera switches, skeleton reuse and stable terrain and frame graphs. These runs cannot isolate the framework's overhead. The stationary comparison samples both modes within a single launch.

The stationary RTX 3080 benchmark used four five-second blocks in Default, effects, effects, Default order. Each block discarded its first two seconds. The median GPU frame was 1.806 ms for Default and 1.854 ms with both samples enabled. The individual median GPU timestamps were 0.032 ms for Color balance and 0.013 ms for Vignette. Median presentation intervals varied in the opposite direction (10.418 vs 9.267 ms), so these measurements do not establish an FPS improvement. The estimates cover these two simple effects, not arbitrary custom shaders or the cost of toggling the graph.

## Scope

Phases 1â€“5 provide the baseline, bindings, native NFX chain, game-themed panel and local presets. The example effects are opt-in. The planned filmic tonemapping, revised lighting, atmosphere and bloom are separate visual work.
