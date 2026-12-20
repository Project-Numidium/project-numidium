# Seyda Neen camera and first-person animation diagnosis

## Implementation and retest

The production changes apply the current first-person pitch and offset before OSG evaluates the skeleton. Animation time and the aiming blend still advance once. Standing turn tracks remain available to third-person actors. The simulation now builds one ID lookup and one player list per decision pass, preserving same-cell and interaction checks.

Private games still update Random100 each tick. Routine rolls and the fractional clock no longer request an immediate full simulation save. The existing five-second checkpoint and explicit saves include both. Travel and approved time jumps request a simulation save. Hosted games retain the existing Random100 save trigger. The database schema and network protocol are unchanged.

| 144 FPS cap, stationary with fists drawn | Original | Retest 1 | Retest 2 |
| --- | ---: | ---: | ---: |
| Mean FPS | 113.4 | 132.5 | 133.8 |
| 95th percentile frame interval | 14.88 ms | 8.84 ms | 8.99 ms |
| 99th percentile frame interval | 24.00 ms | 12.60 ms | 11.14 ms |
| Frames over 12 ms out of 499 | 98 | 6 | 4 |
| Neck matched current target out of 250 pitch frames | 0 | 250 | 250 |
| Simulation writes per publication frames | 88/88 | 2/75 | 2/75 |
| Median time for 56 spawn checks including indexing | 10.82 ms | 0.28 ms | 0.27 ms |

These [instrumented runs](../ai-tests/camera-fixes/comparison.log) used the original input injection and timers with no experimental pose or save overrides. One 43.6 ms frame spent 41.1 ms in rendering traversal. Some other isolated stalls remain unexplained. A separate run using the [unmodified RelWithDebInfo executable](../ai-tests/camera-fixes/native.log) with facing supplied by a scripted control fixture averaged 127.3 FPS and had seven frames over 12 ms.

The production executable [resumed a copy of the original diagnostic save](../ai-tests/camera-fixes/oldsave.log). The world ID, character ID, cell and coordinates matched. [Integrity and foreign key checks](../ai-tests/camera-fixes/checks.log) passed on 36 test databases. [All ten preset tests](../ai-tests/camera-fixes/ctest-final.log), [weapon, save, map resume and hosted world checks](../ai-tests/camera-fixes/integration.log), [travel to Balmora](../ai-tests/camera-fixes/travel.log) and [Fargoth dialogue](../ai-tests/camera-fixes/dialogue.log) passed. The travel log still reports an unsupported outsidebanner playgroup command. Testing used local sessions and disposable profiles.

## Original investigation

The single-player camera followed input in the same frame. The first-person rig was one frame behind in pitch. Two periodic main-thread costs made that gap more visible and disrupted the whole view.

## Test conditions

I used a disposable instrumented build based on the existing MSVC x64 RelWithDebInfo objects and working tree at 531df7fccf, including local edits. I started a new single-player world with Morrowind.esm in Esm3ExteriorCell:-2:-9 at 1280×720 with a 144 FPS cap. I injected repeatable oscillating deltas at InputManager::applyLook. The normal Luau look handler and player controls ran, with a scripted weapon toggle on input step 125. The logs confirmed the hand-to-hand stance. I measured 250 frames of vertical movement and 249 of horizontal movement after warm-up. A Balmora Guild of Mages test served as an interior comparison.

These are engine frame intervals, including the limiter, measured with the next frame's delta. They exclude monitor presentation and physical mouse latency. The tests used a separate profile, no expansions and no existing save. Both exterior profiles logged missing snow and blizzard meshes at startup. Short runs include background world loading and have variable outliers.

| Run | Mean FPS | 95th percentile frame | 99th percentile frame | Frames over 12 ms |
| --- | ---: | ---: | ---: | ---: |
| Exterior baseline with detailed timers | 113.4 | 14.88 ms | 24.00 ms | 98 of 499 |
| Exterior combined prototype with detailed timers | 133.3 | 8.85 ms | 11.71 ms | 5 of 499 |
| Interior baseline with basic timers | 142.8 | 7.36 ms | 8.13 ms | 0 of 499 |

The combined prototype still had a 42 ms outlier, with 39 ms in rendering traversal. The results demonstrate a reduction in recurring stalls. They do not establish the cause of every individual slow frame.

## Evidence and recommended fixes

1. **Keep synchronous local movement.** The local branch of [NetworkView](../apps/numidium/mwluav2/networkview.cpp#L1082) calls [Session::advanceLocal](../components/network/session.cpp#L339) directly. [Server::advanceLocal](../components/network/server.cpp#L1108) integrates fractional frames too. Requested facing, returned facing and the camera angles matched across all 499 measured frames at recorded precision. In the detailed baseline, median input, control sampling plus combat input, and client network update took 0.043, 0.051 and 0.007 ms respectively.
2. **Update the first-person neck before skeleton traversal.** [Engine::frame](../apps/numidium/engine.cpp#L626) runs the OSG update traversal before [Client::preRender](../apps/numidium/mwluav2/client.cpp#L266) advances animation. [NpcAnimation](../apps/numidium/mwrender/npcanimation.cpp#L713) sets the controller after it has already been consumed. For all 250 pitch frames, the neck rotation matched the preceding target. The 95th percentile discrepancy was 2.36 degrees. A test-only current-pitch substitution using the unarmed 0.75 factor removed the mismatch. For a production fix, preserve the aiming factor and offset and avoid advancing the animation clock twice. Test ranged aiming, view switches, pause and camera collision.
3. **Skip standing turn tracks on first-person arms.** [The Luau controller](../files/data/scripts/numidium-v2/morrowind/animation_controller.lua#L379) selected turnlefthh and turnrighthh on stationary yaw. [The native controller](../apps/numidium/mwmechanics/character.cpp#L2331) excluded first person. Gating the turn branch in the test kept idlehh. With only the pose and turn changes, the 99th percentile frame-to-frame displacement of the right hand in camera space during yaw fell from 0.345 to 0.0072 game units. The frame-time spikes persisted.
4. **Separate frequently changing state from immediate durable writes.** Every one of 88 publication frames in the detailed baseline ran [WorldStore::saveChanges](../components/network/worldstore.cpp#L436) on the input path. Median save time was 5.40 ms, including 3.08 ms in [writeSimulation](../components/network/inventorysave.cpp#L364) and 2.19 ms committing SQLite. [MWScript global changes](../components/mwscript/runtime.cpp#L63) marked the simulation dirty almost every tick because the main script changed Random100. [Calendar](../files/data/scripts/numidium-v2/morrowind/calendar.lua#L97) also publishes fractional Hour four times per second, which [World::setAttribute](../components/luav2/world.cpp#L467) marks dirty. Suppressing just the Random100 dirty flag in a test reduced writes from 91 of 91 publication frames to 17 of 83. Values still updated. Preserve the existing periodic checkpoint, explicit saves, inventory and travel atomicity, and shutdown durability. Verify save/reload before changing production policy.
5. **Index spawn candidates once per decision pass.** [UpdateSpawn](../files/data/scripts/numidium-v2/morrowind/simulation.lua#L538) scans all active objects for each spawn point every quarter second. The 56 calls together took a median 10.82 ms per pass across 17 passes. A scratch version built one ID lookup and a player list per pass. The same 56 calls took 0.072 ms per pass across 14 passes, excluding index construction. Whole-frame figures above include construction. Preserve visibility, disabled creature cleanup and respawn timing.

## Diagnostic artifacts

The original investigation used [ai-tests/camera-diagnosis](../ai-tests/camera-diagnosis/) for its test binaries, profiles and traces. Only that prototype used test-only substitutions. The implementation retests are under [ai-tests/camera-fixes](../ai-tests/camera-fixes/).

- [Detailed baseline](../ai-tests/camera-diagnosis/slices3/timings.csv) and [combined prototype](../ai-tests/camera-diagnosis/indexed-transient-current/timings.csv)
- [Baseline spawn timings](../ai-tests/camera-diagnosis/slices3/slices.csv) and [indexed spawn timings](../ai-tests/camera-diagnosis/indexed-transient-current/slices.csv)
- [Baseline with dirty-state logging](../ai-tests/camera-diagnosis/verify/timings.csv) and [Random100 isolation](../ai-tests/camera-diagnosis/transient/timings.csv)
- [Pose baseline](../ai-tests/camera-diagnosis/measured/timings.csv) and [pose-only prototype](../ai-tests/camera-diagnosis/current/timings.csv)
- [Interior baseline](../ai-tests/camera-diagnosis/interior/timings.csv)

From the diagnostic directory, run `python stats.py slices3 indexed-transient-current interior` and `python spawn.py slices3 indexed-transient-current` to summarize the captured data. The build scripts evolved between runs and currently represent the final experiment.
