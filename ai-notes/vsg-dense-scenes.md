# Vulkan performance and lighting work after the VSG migration

This sequence follows the paged scenery and frame recording work in `9e4d47ad07` and `c3219d0b7c`. The phase numbers here refer to the subsequent dense scene review. Work in batches of three and measure each change with the same assets, camera path and graphics settings.

## Phases 1–3

1. **Pass profiling.** Set `NUMIDIUM_VSG_PROFILE=1` to log CPU stages, GPU preparation, shadows, reflection and main rendering. The main interval includes compositing and UI. Read queries after the existing frame fence. The intervals describe ordered GPU completion points, so drivers may overlap work between passes. Compare total frame intervals separately.
2. **Foliage and transparency.** Shadow maps draw alpha coverage with GPU-compacted instances and omit additive effects. Full-coverage alpha tests can use the opaque path. Mixed transparent depth bands keep the VSG ordering of actors, hair, particles and scenery. Within a band, compatible runs of 6–32 paged entries use GPU depth ranking and indirect draws. Short runs stay direct. Main and reflection have separate input lists in each fenced frame slot. The foreground water replay reuses the main list.
3. **Paged Hi-Z.** Large solid, stationary triangles populate a conservative 128 × 64 reversed-depth buffer. Four levels cover the current main view. A missing sample, an uncertain near-plane test or an uncovered cell keeps the bound visible. Page and placement tests use the pyramid. Reflections, maps and shadow views never read the main camera's depth. Unchanged static views reuse their results. Transparent ordering can still change as other objects move.

## Phases 4–6

4. **Shadow depth reuse.** Terrain and immutable page casters share a D32 cache, capped at 64 MiB across the cascades. Each layer keeps its own light-space transform until the slice moves beyond its guard, sunlight changes enough to shift shadows or the page set changes. A depth copy seeds the live pass. Actors, world models and moving objects still render each frame. Larger maps keep the original single pass. Set `NUMIDIUM_VSG_UNCACHED_SHADOWS=1` to disable reuse.
5. **Visible water.** Intersect the view with the water plane and pad for wave distortion and filtering. The reflection camera, viewport, scissor and compute visibility use the cropped projection at the original texel density. A hidden plane skips reflection rendering after the initial layout clear. This is a conservative plane test. Land or a building in front of the water can still leave the reflection active. Use `NUMIDIUM_VSG_FULL_REFLECTION=1` for the full view.
6. **Indexed materials and compact commands.** On devices with nonuniform sampled image indexing, sufficient descriptor limits and indirect count support, up to 32 opaque or alpha-tested scenery materials share a table. Main, reflection, shadow and map passes read the same material IDs. The visibility pass reserves command slots for surviving runs in each view and draw group. Transparent color keeps its ordered path. Devices without these features use the per-material path. Oversized command groups fall back to fixed command counts. Set `NUMIDIUM_VSG_BOUND_MATERIALS=1` to force both fallbacks.

## Reproduction

Use a RelWithDebInfo client and the stock Morrowind Data Files directory. The scripts create disposable profiles under `ai-tests/`. Pass the binary as `--numidium` and the data directory as `--data`.

- `scripts/test_vsg_dense.py --variant reference normal bound frustum direct` runs 240 warm-up and 480 measured frames at each of Balmora and Seyda Neen. Compare median and 95th percentile frame intervals alongside the pass means in `metrics.json`. The reference variant disables phases 4–6 together and bound disables only phase 6. The frustum variant disables both model and page occlusion. The direct variant bypasses paged batching.
- `scripts/test_vsg_paging.py --check-occlusion --check-indexed` compares four fixed angles against direct, per-material and frustum-only rendering. Omit `--check-indexed` on devices without the optional features. The initial pitch sweep checks skipped reflections and the stationary shots check cascade reuse. It also checks that the main and reflected bins merge draws. The optional `NUMIDIUM_VSG_OCCLUSION_STATS` counter counts rejected bounds, including regions and individual instances. Keep it off when measuring GPU speed.
- `scripts/test_vsg_exteriors.py --cycles 3 --effects --night` checks paging, weather and repeated transitions. Use `scripts/test_vsg_interiors.py` for the Morrowind and Oblivion interior and resize checks.

## Phase 4–6 measurements

The same RelWithDebInfo client ran the stock camera sweep on a GeForce RTX 3080 with a 1904 × 993 swapchain, three 1024 shadow maps and 512 reflections. Run A used reference then normal. Run B reversed that order. Each row pools 960 measured frame intervals. GPU columns are means of the corresponding pass timestamps. Times are in milliseconds. Groups refer to paged scenery only.

| Scene | Mode | Groups | Median A / B | Pooled median | Pooled p95 | Shadow GPU | Reflection GPU | Total GPU |
| --- | --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| Balmora | reference | 339 | 15.19 / 15.02 | 15.10 | 18.32 | 1.41 | 1.92 | 5.71 |
| Balmora | normal | 47 | 16.67 / 14.91 | 15.60 | 23.92 | 0.46 | 2.11 | 4.94 |
| Seyda Neen | reference | 329 | 15.16 / 15.61 | 15.35 | 19.25 | 1.21 | 1.92 | 5.14 |
| Seyda Neen | normal | 39 | 15.24 / 15.34 | 15.28 | 18.41 | 0.43 | 1.76 | 4.48 |

Shadow work and total GPU time fell in both runs. Reflection time rose in Balmora despite the smaller viewport. Overall frame time varied, especially in the first optimized Balmora sweep. The next batch should track CPU frame pacing alongside GPU work. These measurements do not establish a general FPS improvement.

Four Seyda Neen angles passed against direct, bound and frustum-only rendering. The initial tilt skipped ten reflection frames. Check the river view at frame 175 when changing viewport handling. The camera must carry the cropped viewport because VSG pushes it when recording the view.

## Phase 6.5 — client diagnostics

The shared application script owns the shortcuts, layout, colors, display modes and graphs. F3 cycles through FPS, timings with a graph, detailed timings and geometry, then off. F4 toggles the resource panel independently. These are reserved key presses. Repeats and captured rebinding events do not toggle the panels. Neither panel takes pointer or keyboard focus.

The client publishes frozen snapshots through `PerformanceService` from `EngineReady`. The overlay refreshes five times per second. Both panels start closed. Closing the last panel disconnects the update callback. The existing log profiling switches remain independent.

- FPS uses total elapsed time across up to 120 consecutive present completions. The 1% low is the reciprocal of the mean interval in the slowest 1% of this window, rounded up to a whole number of samples. Each graph bar retains the larger of two intervals, with a 40 ms display ceiling. Peak reports the unclipped value.
- CPU and GPU rows sample recent work and can refer to different frames. Motion and rigid-body timings are parts of local simulation. The client pre-render measurement includes Luau callbacks and UI layout. Dashes mean no sample is available. GPU timestamps and visibility counters are read after a frame slot's existing fence. The display does not issue a GPU wait.
- Main indirect counts include nonempty visible model and opaque or cutout page runs. Visibility counts mesh placements. A single entity can contribute several placements. Triangle counts are before rasterization. Direct actors, transparent color lists, terrain and auxiliary passes are outside these counts. Groups and runs describe the loaded batches, including transparent page runs.
- F4 reports process resident memory where available, current cache entries, cumulative cache hit percentages, work queues and the active terrain and page selection. Resident memory is not GPU memory.
- Run `scripts/test_vsg_diagnostics.py --numidium <client> --data <Morrowind Data Files> --oblivion <Oblivion Data>` to compare the closed, compact, graph, detailed and resources-only captures and measure pre-overlay, visible and post-overlay intervals. Run the SDL input test separately for key classification and repeat suppression.

## Phases 6.6–6.9 — continuous exterior streaming

- **6.6.** Set `NUMIDIUM_STREAM_PROFILE=1` for inclusive wall times of at least 1 ms. The log distinguishes simulation ticks, scripts, actor placement, region loads and eviction, geometry, physics construction, client grid and cell work, terrain waits, navigation, scenery and background preparation. Nested spans overlap. The regular VSG profiler still measures compilation and GPU passes.
- **6.7.** A session worker prepares static query scenes with the neighboring geometry needed for sweeps across seams. Only the simulation thread registers objects and applies current door positions, mechanisms and disabled bodies. Simulation never waits for a worker result. Missing or failed preparations use the authoritative on-demand path. Worlds with dynamic rigid bodies retain synchronous initialization.
- **6.8.** Continuous movement retires and activates peripheral cells one at a time, keeping each cell atomic for gameplay and navigation. Initial loads, teleports and interiors retain the synchronous path. A captured set of immutable scenery models and placement transforms feeds an independent VSG branch. The previous selection stays visible while the replacement is built. Only the main thread publishes it and schedules Vulkan compilation. The client cell preloader also cooks Jolt meshes and both terrain triangulations. Nearby door preloading still follows the existing settings.
- **6.9.** Morrowind sets `ExteriorLookAhead` to eight seconds in the trusted locomotion module. This is an internal game policy, independent of the client's terrain prediction setting. The existing server exterior grid projects actual displacement toward the next cell and replication strip. The session bounds its work at 24 queued requests, 12 ready scenes and 36 recently read collision sources. The client prioritizes predicted exterior positions and retains up to 32 terrain tiles. The Jolt mesh cache holds up to 2,048 cooked shapes with matching source identity and signed child transform.

### Autosave comparison

Use `python scripts/test_vsg_streaming.py --numidium <client> --profile <profile-directory> --world <private-world-UUID>` with a Morrowind save named Autosave and a clear path ahead. The test duplicates the world, settings and client resources in a temporary directory, holds run and forward, and reports the observed camera grid, CPU and present intervals after the first 60 updates. The test leaves a log under `ai-tests/`. Sampled frame times can repeat between updates. Keep the source game closed while copying a live database.

The Ascadian Isles route moved from (0, -6) to (0, -7) and brought in the row containing Pelagiad. The instrumented baseline spent 410.7 ms in one server tick including two physics loads of 211.3 and 189.6 ms. The later client grid change took 94.0 ms, including three cell loads of up to 35.6 ms each. The largest observed present interval was 416.3 ms. See `ai-tests/spin/trace66/log.txt`.

The final forward run and 36-second out-and-back run recorded peak server ticks of 17.3 and 12.6 ms, and peak individual client cell loads of 4.5 and 10.1 ms. Neither required an on-demand physics build during measured movement. The largest sampled intervals were 53.2 and 47.9 ms, with 31.3 and 27.2 ms respectively in VSG compilation. See `ai-tests/spin/final69/` and `ai-tests/spin/back69/`. A separate per-update test sampled 1,741 intervals with 8.4 ms median, 13.2 ms p95 and 34.2 ms peak. The 33 ms target remains open. Recheck the route during phase 8, particularly the cost of compiling and uploading replacement pages.

The automated nighttime teleport route with effects completed 14 moves in 38.0 and 38.5 seconds, including the guild interior and return. Peak resident memory was 2,175 and 2,136 MiB. An earlier run returned to the interface after move nine with no cause in the log. The test now records disconnect reasons. Neither repeat reproduced the interruption.

## Phases 7–9

7. **Terrain passes.** Each region packs up to four blend maps into RGBA and binds four ordinary samplers. Additional layers use an additive depth-equal pass. Layers share lighting, shadows and fog while retaining per-layer output encoding. The initial Autosave selection had 1,138 layers in 353 passes. Stock Seyda Neen had 841 in 286. The fixed-angle check in `scripts/test_vsg_paging.py --check-indexed --check-occlusion` covers both material binding paths and compares against direct rendering. Comparing four batched captures against the pre-change build gave mean absolute RGB differences of 0.68, 0.22, 0.02 and 1.82 on a 0–255 scale. Water and actors vary with frame time.

8. **GPU page reuse.** Each alternating scenery branch retains one selection of packed geometry keyed by ordered meshes, material slots and occluder flags. A cold branch shares immutable geometry with the active branch. Transform, command, placement, region and depth storage grow with headroom. Descriptors use logical byte ranges and mapped sort/readback storage stays private. Adjacent changed 4 KiB ranges in placement and occluder inputs share transfers. Many offsets can still change together when runs shift. Add `--check-reuse` to the streaming test above for page reuse counters.

   A 256-pixel local map tile entering or leaving the minimap caused two complete graph recompilations during movement in `ai-tests/streaming-sv_kzkxp/`. Map targets now keep their compiled views and update their cameras. Four targets are reserved for tiles up to 512 pixels, with one retained for larger tiles. Large map requests can still grow the set. The pool belongs to the current scene.

9. **Clustered lighting.** The CPU bins up to 128 visible point lights into 10 x 6 x 12 eye-space cells. World geometry, reflected views, terrain and water use the same masks. Ordinary forward lighting remains the default. The tested Autosave profile already enabled clustering. Morrowind's Luau v2 settings page hides classic falloff and maximum lights while clustering is active. The Luau method signature is unchanged. `scripts/test_vsg_interiors.py --check-clustered` compares fixed views against ordinary forward lighting with a 64-light budget. The Imperial Prison had six visible lights and Balmora's Guild of Mages had nine. Both scenes fit within the ordinary budget.

### Autosave verification for phases 7–9

Two isolated 16-second runs per build used the same Ascadian Isles save, run direction, settings and grid crossing from (0, -6) to (0, -7). The first 60 updates are excluded. These numbers pool sampled present intervals and can include repeated samples. The first final run overlapped the end of the preset test suite.

| Build | Samples | Median | p95 | p99 | Peak | Peak compile wait |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| a5c614592f | 3,309 | 8.64 ms | 13.91 ms | 20.22 ms | 37.42 ms | 22.75 ms |
| 471ea46a19 | 3,416 | 8.44 ms | 13.45 ms | 17.37 ms | 26.74 ms | 7.11 ms |

Baseline logs are in `ai-tests/streaming-_g9yn5ch/` and `ai-tests/streaming-a7ihhlaj/`. Final logs are in `ai-tests/streaming-lia6t4_f/` and `ai-tests/streaming-3301rnru/`. Both final runs reused 49 of 49 geometry groups on the first scenery swap, then 675 of 736 groups and 75 of 75 device allocations on subsequent updates. Neither triggered another full graph rebuild during measured travel. Before the cold branch shared geometry, one interval reached 45.96 ms on update 90 in `ai-tests/streaming-3vqgl89c/`. The final route met the 33 ms target in these runs. Initial loading, longer routes and other profiles can behave differently.

All 31 preset tests passed. The nighttime travel test with water and shadows completed 14 moves in 37.5 seconds with a peak working set of 2,204 MiB. Both interior lighting comparisons measured zero mean RGB error at sampled pixels. An isolated Luau menu check confirmed that changing the setting hides and restores both forward-only controls.

## Phases 10–12

10. **Linear HDR and tone mapping.** The world, sky, reflection, temporal history and water targets use RGBA16F when the device supports sampling, filtering and blending that format. Lighting and transparency accumulate in linear space. A fixed exposure, shadow lift and soft highlight shoulder convert the result for the existing display and post chain. The swapchain remains SDR. UI, local maps, previews and first-person models retain their own passes.
11. **Ambient occlusion and contact shadows.** The existing composite shader reconstructs eye positions and one-sided normals from reverse depth. Eight neighboring samples estimate occlusion and five short steps toward the directional light check contacts on shadowed exterior views. These are screen-space approximations applied to the combined color. They cannot see off-screen blockers or separate emissive light. Clear depth and visible water skip the calculation. The camera-side transparent bin draws afterwards in water views.
12. **Materials and shadow filtering.** Authored specular materials respond to view angle and normal-map variation. Negative lights keep their sign. Four depth gathers cover a 4 by 4 cubic shadow kernel with per-tap receiver-plane correction. The classic path uses one gather for bilinear filtering. Alpha-tested caster coverage is unchanged.

The client calls `LightingService:SetProfile` from `world_ui.v2.lua` when the service is available. The two games supply their own profiles in their Luau v2 startup modules. Exposure is a linear multiplier between 0.01 and 16. AmbientOcclusion, ContactShadows and ShadowSoftness are strengths from 0 to 1. Passing nil or using an unsupported target format selects classic lighting.

### Autosave comparison

`scripts/test_vsg_streaming.py --capture-views` captures five stationary views without forcing player movement. Add `--classic` to reset the profile in the temporary copy. Capture and timing runs are separate. The local comparison in `ai-tests/lighting-autosave.html` uses `streaming-srvsdcb5` (classic) and `streaming-8gbkggjp` (enhanced). Logs confirm the target change. The initial linear conversion lost dark detail. After tuning, the percentage of the hillside capture with average RGB below 6/255 dropped from 18.0% to 0.6% versus 0.3% classic, sampling every fourth pixel. Water, animation and moving actors vary between runs.

Before moving profile ownership to the shared presenter, two 16-second travel runs per configuration crossed the same two cell boundaries from Pelagiad at 1920 by 1009. The paired order was classic, enhanced, enhanced, classic. Pooling sampled present intervals after 60 warm-up updates gave the following results in milliseconds.

| Configuration | Samples | Median | p95 | p99 | Peak | GPU median | GPU main median |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| Before, 2a2994183c | 3,558 | 8.30 | 12.10 | 15.92 | 30.89 | n/a | n/a |
| Same build, classic | 3,576 | 8.38 | 12.47 | 16.55 | 36.83 | 2.51 | 1.18 |
| Same build, enhanced | 3,598 | 8.26 | 12.39 | 16.16 | 33.66 | 2.57 | 1.24 |

Baseline log suffixes are `0lqghlms` and `5129xfi3`. Classic suffixes are `g2fsw4ld` and `18p9putr`. Enhanced suffixes are `z24rn877` and `k3r7ehd6`. The median GPU cost increased by about 0.06 ms. Frame time differences are within run variation. Each enhanced run crossed 33 ms once near the first transition. Those samples reported about 15.5 ms in scene work, 5.4 ms compiling, 10–11 ms of local simulation and 2.2–2.3 ms on the GPU. GPU samples can lag the CPU. Keep the 33 ms target open for the final performance checks.

### Final build repeat

After moving the profile to the shared presenter, repeated in the opposite order (enhanced, classic, classic, enhanced). Both paths had longer intervals in this session. Compare within each pair of configurations. The renderer and shaders were the same between the two sets of measurements apart from the way the client supplies the profile.

| Final build | Samples | Median | p95 | p99 | Peak | GPU median | GPU main median |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| Classic | 3,112 | 9.44 | 14.30 | 18.65 | 37.82 | 2.59 | 1.20 |
| Enhanced | 3,181 | 9.16 | 14.74 | 18.93 | 37.63 | 2.62 | 1.25 |

Classic logs are `9p4wh2i0` and `oyhbpiok`. Enhanced logs are `_0251_ef` and `li3fb7qd`. Each configuration had three intervals over 33 ms. Two were associated with the first cell crossing. The other coincided with 18.5–19.4 ms in compilation near the end of the route. Median intervals improved slightly, upper percentiles went up and overall throughput remains sensitive to simulation and scene updates.

### Compatibility checks

The shared presenter keeps the client profile across cell changes and resets it when leaving the world. This covers the replica scene used by the Imperial Prison, where the full local-world RenderService is unavailable. The diagnostics test verifies the HDR flag in both games. See `ai-tests/vsg-diagnostics-h9ex5hc_` for the two live scenes. The UI remained visible through the title dialog. The preset passed all 31 tests and all 12 spec tests passed with Luau definitions checked. The direct, batched, bound and frustum comparisons passed. Night travel with water and shadows completed 14 moves. The scaled Seyda Neen test in `ai-tests/render-baseline-25d7zhdo` confirmed temporal history, sky blending, post processing, water and shadows together at 960 by 540 with a 1280 by 720 output. The last sampled interval with screenshot readback reached 197.65 ms. Repeating with `--no-frame-capture` in `ai-tests/render-baseline-u_l_uh9x` measured an 8.32 ms median and 13.41 ms peak. Autosave travel runs did not capture screenshots.

## Phase 13 — Atmospheric lighting

The Luau v2 lighting profile accepts optional `SunScattering` and `SkyLight` strengths from 0 to 1. Both default to zero. The Morrowind startup module selects 0.65 and 0.48. Oblivion selects 0.75 and 0.55. These are starting values for art review. The Imperial Prison test checks the profile and indoor rendering. It cannot establish outdoor lighting quality in Oblivion.

The shared Vulkan renderer uses the visible sun direction, disc opacity and altitude to light haze and thin clouds. It applies the same directional falloff to distant fog and reflected views. A sky-colored ambient contribution varies with the surface normal. These are analytic approximations with no extra lighting pass. Skyless scenes, underwater views and classic profiles disable both additions. The weather, sun path and per-game defaults stay with the game scripts.

Compare the five Pelagiad Autosave views in `ai-tests/atmosphere-autosave.html` using the divider. The left side is phase 12 (`streaming-5vpbab6m`) and the right side is phase 14 (`streaming-qxdk4w1p`). Screen-space averages, sampling every fourth pixel in both axes on a 0–255 scale, changed from 137.3 to 148.8 facing the sun, 65.6 to 67.8 facing the hillside and 35.8 to 36.6 looking down the shore. The new halo extends beyond the disc. The character silhouette and water reflections remain visible. The classic images (`srvsdcb5` and `s9j2fue8`) differed by at most 0.2 in mean brightness across the five views. Water, actors and lantern flicker vary between runs.

## Phase 14 — Streaming and compatibility

The phase 12 trace showed a cold terrain update spending 16.3 ms on the frame thread for 11 new chunks with 261 layers. Terrain preparation now uses a soft 1 ms budget between chunks. The frame thread reads live blend maps, and a worker receives copied filenames to load missing textures. The old stitched terrain stays visible until the replacement is ready. The initial load, world changes and large camera jumps remain synchronous. Terrain, scenery and sky signal compilation separately.

Going underwater formerly rebuilt the frame graph to turn off the reflection pass. The renderer now keeps those targets, skips the mirror draw, disables sky blending and invalidates temporal history at the surface. Cloud or moon changes leave the water texture intact.

### Pelagiad travel

Two 16-second runs per build used `scripts/test_vsg_streaming.py --check-reuse` with disposable copies of the same Autosave and settings. All four runs crossed from (0, -7) through (0, -6) to (1, -6). The client used an RTX 3080 at 1920 by 1009 with HDR, a 512 reflection target and three 1024 shadow cascades. No captures ran during timing. Pooling present intervals after 60 warm-up updates gave these times in milliseconds.

| Build | Samples | Median | p95 | p99 | Peak | Over 33.33 ms | GPU median | Exterior update peak |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| Phase 12, c0865a52c0 | 3,077 | 9.35 | 14.56 | 18.96 | 43.61 | 4 | 2.60 | 21.11 |
| Phases 13–14 | 3,424 | 8.61 | 13.13 | 16.67 | 21.94 | 0 | 2.63 | 2.27 |

Baseline logs have suffixes `tkoinw64` and `pm950d5v`. Updated logs are `pvv4lgi6` and `lqyu8bu9`. The worker spent 14.17 and 14.89 ms loading terrain textures. Each updated run reused all eligible scenery page buffers. The main improvement is removing that work from the crossing frame. Simulation cost and run order affect the median. These short tests do not establish a sustained FPS gain elsewhere.

### Longer route

The optional `--seconds 19 --check-water-crossing` run requires an observed change in submersion after warm-up with no further frame graph rebuild. Both `3m4wp0pn` and `_3c73azu` passed. They had 43.43 and 40.93 ms peaks. A 19-second repeat with normal logging (`m8b_rpd4`, `--seconds 19 --check-reuse`) confirmed two intervals over 33.33 ms, 35.86 and 39.53 ms. Median was 9.33 ms, p99 was 21.25 ms and GPU median was 2.60 ms.

The remaining spikes coincide with activating five outer cells after entering the water. Individual client loads reached 13.71 ms at Arvel Plantation and 11.33 ms at Dren Plantation, with object insertion taking 11.80 and 8.60 ms respectively. There were also several simulation ticks and incremental branch compiles close together. Timing fields can lag a present, so these measurements cannot simply be added. The longer route still exceeds 33 ms. Investigate object registration, physics and navigation within client insertion before splitting that work across ticks. Partial cell activation could affect gameplay.

### Compatibility checks

The preset passed 31 tests, the Luau definitions checked successfully and all 12 spec tests passed. The diagnostics run in `vsg-diagnostics-kangnab8` exercised Morrowind and the Imperial Prison, including profiles without the new fields, rejected negative, above-range and NaN values, and restored each game's profile. The title and exit dialog overlay also passed. Night travel with effects passed 14 moves in `vsg-exterior-ouos7tk2`. The direct, batched, bound-material and frustum-only comparisons passed in `vsg-paging-dxezs057`.

The Seyda Neen scaled rendering test (`render-baseline-kx4jj_so`) ran HDR, three shadow cascades, water, temporal reconstruction, sky blending and post-processing together at 960 by 540. Screenshot readback coincided with a 200 ms interval. The `--no-frame-capture` repeat (`render-baseline-ftx10p22`) measured a 10.07 ms median and 15.63 ms peak.

## Exterior activation follow-up

At Arvel Plantation the diagnostic trace spent 12.3 ms setting up nine NPCs. The client now builds the skeleton immediately and defers body and clothing meshes while an exterior NPC is masked. Active-grid scenery also skips objects that will need a live animation controller. The preloader covers the predicted diagonal corners within the existing outer ring.

Continuous travel gives each activation a submission frame. If the next frame has already spent over 5 ms on CPU work, the client can wait for a lighter frame until a 50 ms deadline. This applies only to the queued outer strip. Each cell still enters the world, physics, scripts and navigation together. Spawns and teleports remain synchronous. Server motion updates preserve event order and replication without copying the whole actor. Morrowind's Luau v2 combat module selects the groups it needs to tick.

### Autosave measurements

Use `scripts/test_vsg_streaming.py` with `--seconds 22 --min-activations 5 --check-reuse` on a copy of the same Pelagiad Autosave. The longer duration allows the five loads to finish. Compare only the interval from the first unload through four sampled presents after the final load. Every row below loaded Fields of Kummu, Arvel Plantation, the same two Ascadian Isles cells and Dren Plantation in order. The baseline is the 19-second normal logging run from phases 13–14. Times are milliseconds.

| Run | Intervals | Median | Peak | Over 33.33 | Sum of intervals | Sum of client loads |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| Before, `m8b_rpd4` | 19 | 18.37 | 39.53 | 2 | 366.36 | 37.45 |
| `lj613dk7` | 28 | 12.62 | 29.37 | 0 | 408.15 | 32.53 |
| `melmdkyt` | 27 | 13.37 | 34.81 | 1 | 435.40 | 34.27 |
| `6cw3f_3j` | 29 | 12.65 | 26.95 | 0 | 417.41 | 31.27 |
| `qi29viyd` | 27 | 13.33 | 27.48 | 0 | 387.37 | 31.91 |

Across the four updated runs the median transition frame was 13.06 ms. The single interval above 33.33 ms was between unloading and the first incoming load. The transition spanned more frames and took about 21–69 ms longer overall. The benchmark excludes a run that never activated the outer cells and earlier runs under heavy competing load. Different system loads and one normal baseline limit the comparison.

The separate water crossing test `jzq7923j` peaked at 26.87 ms and passed the frame graph check. Night travel with effects passed ten moves in `vsg-exterior-sig9zd5g`. All 31 preset tests passed, including the new actor motion notification and replication checks.

## Rapid perspective switching

Switching from the world camera to the hands view used to change the VSG frame graph. On the FPSTest snapshot each change rebuilt that graph in a median 22.31 ms, already longer than an entire frame at 60 Hz. Rebuilding the player skeleton and regrouping the rest of the actors added more work.

1. Keep the first-person view registered for the lifetime of the actor renderer. Its projection follows the first-person FOV and the active camera.
2. Retain world depth on the scene target and reserve window depth for the hands. The final composite leaves depth untouched. This requires an offscreen target even with all effects disabled.
3. Keep player branches separate from NPC grouping and compilation. Record only the active player view. Geometry for the other view is retained only while the player root still matches.
4. Keep one inactive player rig, including its clip library and attachments. Rebind playback on the active rig using the existing Luau controller. Refresh changed equipment, lights and ammunition on reactivation. A full character rebuild discards the saved rig.
5. Select terrain pages around the player while the camera is attached. Static cameras use the eye. Visibility still uses the eye for every view.
6. Run `scripts/test_vsg_streaming.py` with the usual private world arguments and `--snapshot FPSTest --check-perspective --seconds 13`. Repeat with `--classic`. The check observes 60 actual renderer transitions after warm-up and rejects repeated first-person rig creation, repeated terrain replacement or any full frame graph rebuild. Frame timings are reported separately so the check does not depend on hardware speed.

### FPSTest measurements

Isolated copies of the Balmora save, RTX 3080, 1920×1080, three seconds of warm-up followed by ten seconds with 60 switches at 150 ms intervals. The original world and settings were left untouched. These are stationary measurements with profiling enabled.

| Run | Mean FPS | Median ms | p95 ms | p99 ms | Peak ms | Frames over 33.33 ms | Graph rebuilds | Skeleton builds |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| Before | 92.92 | 9.42 | 35.41 | 39.46 | 54.37 | 59 | 60 | 60 |
| Renderer changes alone | 133.54 | 7.45 | 10.68 | 12.91 | 16.13 | 0 | 0 | 60 |
| Both rigs retained | 127.63 | 7.10 | 11.77 | 15.52 | 25.33 | 0 | 0 | 0 |
| Final verification | 138.85 | 6.05 | 10.19 | 12.05 | 17.84 | 0 | 0 | 0 |

The renderer change removed the large stalls on its own. Retaining the rigs also reduced the two-branch player compiles from 60 to one on first use. The timing spread between runs is too large to assign the difference in mean FPS to the rig cache. No terrain rebuild occurred in either the baseline or final 1080p measurement. In separate 1920×1009 default and classic tests, the initial 119 terrain chunks stayed in place.

Visual checks covered drawn and sheathed equipment, melee and spell actions, shallow water and underwater swimming. The Morrowind equipment, guild effects and Oblivion prison scene checks passed. All 31 preset tests passed on rerun after a temporary world rename failed on Windows.
