# Graphical worker queries and standing identities

Local continuation of `677ac81332` on `migrate-to-jolt`. The default is still Bullet. Jolt does not retry a failed query on Bullet. The desktop is still a mixed **build** with native resource, scheduling and debug dependencies. No changes to the shared character algorithm, gameplay scripts, either terrain surface, tolerances or frozen traces.

## Dispatch and coverage

- The scheduler joins outstanding work before replacing the worker view or changing the placement registry. Each batch owns its pose, group, mask and placement tables with monotonically allocated IDs. Pre-step publishes the moving bodies before concurrent reads. Temporary hit handles are checked against the batch generation. Standing and projectile results keep the placement number and resolve the current game pointer on the main thread. Removed placements resolve empty.
- Oriented sweeps use the registered Jolt shape and rotation, report candidates in travel order and handle an initially overlapping actor with horizontal correction. The reverse-motion test, short support probe, water, actor exclusions, hypothetical poses for recovery and trace-down checks stay in the graphical adapter. Actor sweeps notify eligible projectile owners and continue to the blocker. Projectile motion ignores source and caster, respects the two masks and handles water and projectile pairs.
- Native `ActorTracer` probes on pinned OpenMW and Numidium/Bullet matched for self, approach, departure, ignored actor, rotated box and support. Jolt tests include four concurrent readers, placement changes, recovery, water, projectile queries and notification, and installed Guild rug movement. The direct `numidium-physics-worker` test invokes the graphical movement solver with a null Bullet collision world. It checks support and penetration recovery. It links the desktop library and is not an isolation test.
- Live v2 prediction uses `castWorld` in `mwluav2/client.cpp` and `networkview.cpp`. I found no external caller of the older `PhysicsSystem::stepSimulation` or `setActorActive` in this checkout. No extra movement tick was added. Live cylinder hits establish the active prediction path. The worker traces establish direct solver coverage, not live scheduler dispatch, real projectile combat or multiple simultaneous peers.

## Passive seam observations

`standing.py` captures each executable twice in its own CSVs. A and B are adjacent boxes centered at Y = -32 and +32 with a shared edge at zero. The player has radius 16, height 120 and feet at Z = 1. The observers only read post-move state. The native flags are equality tests on the returned standing object, matching the pinned `GetStandingPC` contract. The fixture does not run the whole OpenMW script VM. The extra v2 columns invoke the real registered Luau query on passive same-parent references in a controlled context.

| Starting Y | OpenMW 1643e55d60 A/B | Numidium/Bullet A/B | Jolt shared, worker and graphical solver A/B | v2 script A/B |
|---|---|---|---|---|
| -32 | 1/0 | 1/0 | 1/0 | 1/0 |
| -0.125 | 0/1 | 0/1 | 0/1 | 1/1 |
| 0 | 0/1 | 0/1 | 0/1 | 1/1 |
| +0.125 | 0/1 | 0/1 | 0/1 | 1/1 |
| +32 | 0/1 | 0/1 | 0/1 | 0/1 |

All three ticks per offset retained (0, Y, 1) and grounded state. The current v2 handler in `morrowind/mwscript/functions/queries.lua` uses proximity and height. It reports both floors on 9/15 rows, even with the native control. This independent script mismatch fails the check. Changing that script to require exact authoritative identity would be a separate gameplay change.

Across the 120-tick moving seam, both controls select A through tick 26, then B except for ticks **30, 34, 36, 38, 39 and 40** where they select A. Both Jolt paths keep B on those six ticks. The movement comparison finds no pose error above 0.1 or grounding change. This can change a passive platform trigger. These six failures are distinct from the pre-move support probe at tick 32. Neither a proximity test nor retaining the previous owner reproduces the native sequence. No rule was added to force an owner. See `ai-tests/standing-ma8reh3z`.

## Validation

- Opt-in Windows RelWithDebInfo built all eight listed targets. CTest passed 15/15. Runtime, prediction (zero corrections), synthetic server physics and Guild probes passed. The installed rug suite includes placement 56841, stepping on, leaving backward, overlap, jump, landing and obstructions. The WSL focused Jolt and graphical adapter binaries built and passed without Bullet. A complete Linux game/server SDK was unavailable.
- Real gameplay passed on rerun in `jolt-runtime-m1ugbm1a` (New Game, SQLite resume, dedicated loopback with isolated server) and `jolt-runtime-2zd3z6oi` (shared dedicated loopback). Both exercised network movement and runback animation. Two separate runs failed after reaching RESUMED_WORLD. In `jolt-runtime-khax7wmm` the frame-48 pause-menu assertion failed. In `jolt-runtime-g7d1x312` the frame-13 gesture assertion in the singleplayer fixture failed. Fresh unmodified reruns passed. The cause is unconfirmed. No assertions were suppressed.
- `physics-jolt-l7gj5k1c` fails the full differential. 22/24 movement scenarios agree. Stairs diverge at tick 24 (feet Z 1 vs 17) and seam support at 32. All 12 interactions and 313 radius-zero placement queries agree. Radius 8 changes targets at 481437, 113846 and 113980 and two distances. The isolated motion and cell probes still report the known disagreements. Both installed server movement runs pass jump and landing and fail headwind. Both terrain controls are preserved with zero changes on either side. Strict client/server radius-zero terrain still differs 4/4 synthetic and 2420/4096 installed, radius 8 agrees. A concurrent relink locked the earlier cell executable. The complete rerun above used finished binaries.
- The restored default passed CTest 12/12 twice, the frozen baseline (`physics-baseline-mdbbcc_l`) and the private, resume and loopback controls (`jolt-runtime-qw6brb10`). The strict run (`physics-baseline-fvpwf93i`) exited 1 for pre-existing stairs, seam and storm differences. Both sorted terrain logs matched the saved Phase 5 controls exactly. The map hook is unset and the three Jolt options are off.

## Windows linkage and next isolation step

`audit_link.py --consumers` matches undefined symbols in MSVC COFF and bigobj files to Bullet symbols in the actual map. It scans duplicate base names separately. This identifies candidates even when the linker can discard a function. The map is the evidence for static linkage. DLL samples alone cannot show it.

- Desktop map includes 60 BulletCollision objects (6177 entries), 5 LinearMath (579) and 106 Jolt (16066). Of 819 mapped member names and 909 matching object candidates in the three engine libraries, 12 reference mapped Bullet symbols. In components these are bulletnifloader (47), bulletshape (60) and navigation (1). In numidium-lib they are mwphysics/actor (6), contacttestwrapper (2), heightfield (5), movementsolver (1), mtphysics (4), object (4), physicssystem (27), projectile (20) and trace (1).
- Both dedicated maps have zero Bullet objects and 106 Jolt objects each. No Bullet imports appeared in 30 staged desktop images or either set of 14 server images. Live module samples in `worker2-modules.json` found no Bullet DLL. The standalone server build with package discovery disabled also had no Bullet reads in 21 compiler, 2 linker and 19 archiver tracking logs. Its headless tests passed.
- Next, split native body ownership from `PtrHolder`. Keep identity, interpolation and simulation state in the common owner. Put collision object allocation, broadphase registration, shape lifetime and native callbacks behind the control implementation for actor, object, projectile and heightfield. Exercise create, transform, ref replacement, removal and late standing/projectile resolution through both providers. Then separate the two desktop library source lists, port the resource manager and animated instances, navigation bounds, scheduler and debug drawing and rerun the audit in an isolated desktop build. Both entry points still link the same numidium-lib today. Do not disable features or use the headless switch to claim desktop isolation.

## Reproduction in this checkout

Use the [existing map hook, standalone configuration, WSL SDK and data prerequisites](physics-client-queries.md) and pinned OpenMW test worktree. Use the MSVC x64 developer shell with dumpbin in PATH. Logs are under `ai-tests/physics-tests` with prefixes worker2 (build and CTest), worker3 (probes, comparison, smoke and maps), worker4 (CSV) and worker2-final (controls). Run checks separately so the strict failures below remain visible.

```powershell
$p = 'apps/numidium_server/physicsparity'
$data = 'C:\Steam\steamapps\common\Morrowind\Data Files'
$t = 'ai-tests/physics-tests'
$bin = 'build/msvc2026-x64/RelWithDebInfo'
$ded = 'ai-tests/jolt-headless/RelWithDebInfo'
cmake --build ai-tests/openmw-build --config RelWithDebInfo --target openmw-physics-reference --parallel 2
cmake --build ai-tests/jolt-headless --config RelWithDebInfo --target numidium-server numidium-physics-headless --parallel 3
cmake --preset msvc2026-x64 -DNUMIDIUM_BUILD_JOLT_RUNTIME=ON -DNUMIDIUM_BUILD_JOLT_TESTS=ON -DCMAKE_PROJECT_Numidium_INCLUDE="$PWD/$t/map-audit.cmake"
cmake --build --preset relwithdebinfo --target numidium-physics-worker numidium-jolt-client numidium-jolt-server numidium-physics-native numidium-physics-jolt numidium-server-test numidium numidium-server --parallel 2
ctest --preset relwithdebinfo --output-on-failure
python -B "$p/standing.py" --jolt
python -B "$p/differential.py" --data $data
python -B "$p/runtime_smoke.py" --data $data --server "$ded/numidium-server.exe"
python -B "$p/runtime_smoke.py" --data $data --only loopback
python -B "$p/audit_link.py" "$ded/numidium-server.exe" "$t/standalone-numidium-server.map" --isolated
foreach ($app in 'numidium-jolt-client','numidium-jolt-server') {
    python -B "$p/audit_link.py" "$bin/$app.exe" "$t/$app.map" --consumers
}
Push-Location $t
& ../jolt-headless/RelWithDebInfo/numidium-physics-headless.exe
$exe = "../../$bin/numidium-physics-jolt.exe"
& $exe --runtime
& $exe --prediction
& $exe --probes
& $exe --probes ../jolt-runtime-ao8etkd6/server.cfg
& $exe --physics
foreach ($cell in 'census','seyda') {
    & $exe --probes "../physics-jolt-44e8ra0k/$cell.cfg"
    & $exe --physics "../physics-jolt-rdv6hjjv/$cell.cfg"
}
& $exe --terrain
& $exe --terrain ../physics-baseline-o1ofiswx/seyda.cfg
Pop-Location
cmake --preset msvc2026-x64 -UCMAKE_PROJECT_Numidium_INCLUDE -UNUMIDIUM_JOLT_ONLY_SERVER -UNUMIDIUM_BUILD_JOLT_RUNTIME -UNUMIDIUM_BUILD_JOLT_TESTS
cmake --build --preset relwithdebinfo --target numidium numidium-server numidium-server-test numidium-physics-native --parallel 2
ctest --preset relwithdebinfo --output-on-failure
python -B "$p/baseline.py" --data $data
python -B "$p/baseline.py" --data $data --strict
Push-Location $t
& "../../$bin/numidium-server-test.exe" --physics-terrain
& "../../$bin/numidium-server-test.exe" --physics-terrain ../physics-baseline-o1ofiswx/seyda.cfg
Pop-Location
python -B "$p/runtime_smoke.py" --data $data --bullet
```
