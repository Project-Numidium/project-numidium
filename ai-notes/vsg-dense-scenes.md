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

## Subsequent batches

- **10–12.** Introduce linear HDR and tone mapping, ambient occlusion and contact shadows, then improve material response and shadow filtering.
- **13–14.** Evaluate atmospheric lighting and finish performance, compatibility and visual checks.

Keep game-specific art direction outside the shared Vulkan implementation. Evaluate changes to lighting against a classic reference before changing the defaults.
