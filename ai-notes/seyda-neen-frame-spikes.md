# Isolated frame spikes in Seyda Neen

I tested the current camera fixes with first-person fists drawn, alternating pitch and yaw in exterior cell (-2, -9). The runs used private single-player worlds, separate fresh profiles, Morrowind.esm, a 144 FPS cap and 1280 × 720 on an RTX 3080. The instrumented RelWithDebInfo copies and CSVs live in [ai-tests/frame-spikes](../ai-tests/frame-spikes/). All probes were confined to those copies.

## Graphics

OpenSceneGraph selected DrawThreadPerContext. The main thread can finish culling and wait for a previous draw in [renderingTraversals](../apps/numidium/engine.cpp). OSG data in the raw timings CSV refers to six OSG frames earlier. The report script realigns those columns. Frame intervals below use consecutive frame starts.

| Run | Draw frame | CPU draw | GPU timer | Following frame interval |
| --- | ---: | ---: | ---: | ---: |
| base | 743 | 46.47 ms | 2.05 ms | 44.69 ms |
| detail | 2269 | 45.01 ms | 2.76 ms | 45.58 ms |
| trace | 573 | 64.22 ms | 3.00 ms | 64.68 ms |
| control | 628 | 47.12 ms | disabled | 47.68 ms |

In the two runs with draw-thread sampling, 44 of 51 and 30 of 34 samples during the long draws fell in nvoglv64.dll or nvgpucomp64.dll. The sampler estimates the draw window from the start of rendering plus cull duration, and only samples after an 8 ms gap since the previous swap started. Sampling can add overhead. The first two runs had no thread sampler. The maximum SDL swap duration in each of these four gameplay windows was below 3 ms.

The leading explanation is first-use driver or shader compilation work. These measurements cannot identify a particular shader, establish the cause of the earlier uninstrumented outlier, or predict Vulkan timings. Keep this scene for testing first-use pipeline creation, caching and frame pacing after migration.

## Exploration map

[Atlas::flush](../apps/numidium/mwrender/atlas.cpp#L88) opens a transaction and calls [GlobalMap::write](../apps/numidium/mwrender/globalmap.cpp#L459). In detail frame 482, synchronous PNG encoding of a 756 × 846 overlay took 22.17 ms, commit took 2.54 ms and the flush took 24.91 ms of a 32.75 ms frame. The control run measured 23.30 ms encoding and 8.50 ms committing. This happened once per run while stationary. The five-second interval limits writes to dirty data.

The existing asyncWritePng helper copies the image but write can still block waiting for it. A future change should encode a snapshot before starting the transaction, keep newer dirty revisions pending, and drain outstanding writes on save, world switch and shutdown.

## Navigation and simulation

Four 37–38 ms simulation spikes in simcheck showed main-thread samples in Recast and collision geometry gathering. [Navigator::findRoute](../components/navigation/navigator.cpp#L162) calls [prepare](../components/navigation/navigator.cpp#L114) synchronously. It walks the rectangle between endpoints with an extra tile on each side and builds missing tiles before searching. This runs even when the player is stationary because NPCs request routes.

The nav run used direct timers around each uncached tile build with both sampling and GPU timing disabled.

| Frame | Frame interval | Simulation | Tiles | Total tile time |
| ---: | ---: | ---: | ---: | ---: |
| 1420 | 85.63 ms | 81.11 ms | 10 | 78.38 ms |
| 1680 | 36.89 ms | 32.51 ms | 3 | 30.43 ms |
| 2328 | 21.69 ms | 17.20 ms | 2 | 14.03 ms |
| 3311 | 14.25 ms | 9.82 ms | 1 | 7.00 ms |

Prioritize preparing likely tiles ahead of route requests or spreading builds across ticks. Preserve authoritative movement, actor shape and geometry invalidation. Distinguish a pending route from an unreachable destination. The trace run also had a single 191 ms simulation outlier before tile timing was added. Its exact cause is unconfirmed. The nav run had a separate 14.85 ms world-store write in frame 2655.

From the scratch directory, use `python report.py base detail trace control simcheck nav`, `python sample_report.py trace control` and `python nav_report.py nav` for the recorded data. The negative GPU sentinel in runs with GPU timing off means unavailable. Thread samples and absolute timings are specific to this machine and build.

## Implementation retest

The [navigation queue](../components/navigation/navigator.cpp) snapshots at most two tiles per authoritative simulation step, with two workers and six outstanding jobs per world. Workers build independent tiles. The simulation installs completed results on the originating navigator and retries waiting actors. A cold route can therefore take several simulation steps to start. The [atlas](../apps/numidium/mwrender/atlas.cpp) schedules compression of an image copy, polls for completion, and commits the result and fog on the owning thread. A forced flush can wait and re-encode if newer exploration arrived.

The comparison used the same camera motion, cap and scene as the nav run. Each run lasted 4,000 frames with 3,694 measured after excluding startup and the final statistics delay. GPU timing and thread sampling were off. NPC routes varied between runs.

| Measurement | Previous nav run | seyda1 | seyda2 |
| --- | ---: | ---: | ---: |
| Newly requested tiles in measured window | 16 | 1 | 13 |
| Peak main-thread tile work per frame | 78.38 ms | 0.50 ms | 3.28 ms |
| Peak simulation time | 81.11 ms | 10.40 ms | 8.87 ms |
| Peak window manager update including map save | 25.50 ms | 2.91 ms | 3.10 ms |
| 99th percentile frame interval | 9.93 ms | 9.44 ms | 11.22 ms |
| Frames over 16 ms | 7 | 3 | 4 |

The new tile timings cover snapshot and submission. Completed tile installation is included in simulation time. The workers built 70 and 88 tiles including startup. PNG compression took 24.39 and 23.63 ms on a worker. Draw stalls of 45.45 and 50.43 ms remained. In seyda1 frame 2194 the interval reached 136.41 ms with 4.77 ms inside the measured frame body. The cause of the remaining gap is unknown. The results support a reduction in the two targeted stalls. Frame percentiles varied between runs.

All ten CTest tests passed after rebuilding stale objects and allowing the fixed-step movement tests to give pending jobs real tick time. The physics test passed three additional consecutive runs. Map reload, hosted network, exterior and multiplayer menu checks passed. The multiplayer menu test used its original host setting for the successful run because local-only hosting skips the invitation window.

The production executable resumed a copy of the previous nav save with matching character, position, map locations, fog and image data. Separate scratch runs changed an overlay after snapshotting, including a shutdown during an artificially delayed encode. The saved images contained the new pixel. Integrity and foreign key checks passed for 36 SQLite databases. The tests used disposable profiles.

From [ai-tests/streaming](../ai-tests/streaming/), run `python compare.py ../frame-spikes/nav seyda1 seyda2` and `python verify.py seyda1 seyda2 forced newer` to check the recorded results.
