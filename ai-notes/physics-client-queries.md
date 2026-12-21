# Phase 7e graphical placement and collision queries

Local work on `migrate-to-jolt` from `5f3056792e`. This remains a development client. The default control, shared solver, existing parity tolerances and both terrain policies are unchanged.

## What changed

- `MWPhysics::ClientQueries` registers a monotonic local placement for each owner and maps the winning hit back to its current game reference. Rebuilding a shape retains the placement. Removal and reinsertion issue a fresh ID. Neither local IDs nor provider handles escape through the graphical result. The anonymous terrain and world-only sentinel remain separate from game and network identities.
- The graphical provider now handles ignored and targeted actor rays, filtered physical Luau queries, camera sphere and ray casts, bounds, line of sight and door and scripted object contacts. Masks apply in both directions before closest-hit selection. Camera-only, visual-only and projectile proxies have distinct categories. Rendered visual picking stays in the renderer. Water crossings use the measured infinite-plane behavior. No branch retries a missed Jolt query with Bullet.
- Actor and projectile poses come from the synchronized simulation pose. Game-thread queries synchronize the dynamic categories they ask for. Worker line of sight selects static layers directly through the locked provider and never reads the owner registry. The registry is not safe to read from parallel movement jobs.
- AI wander uses sphere versus actor proxy bounds, with strict tangency exclusion. The original callback measured an unscaled, origin-centered initial proxy and a 0.02 expansion on each face after updates. The expansion only affects this occupancy test. At X 10 with half width 2, radius 1 hits X 13.01 and misses 13.021. Rotation by 0.5 radians with half depth 1.9 gives an upper X bound of 12.686073647.
- Door contact orientation follows the original point on body B. A box door with half width 1 and a cylinder at X 2.5 of radius 2 yields X 0.5 and normal -X. A mesh at X 1 instead yields X 1 and normal +X. Tests include mask changes and removal.
- Non-NIF scene geometry now goes through a common triangle description. The original OSG visitor measured Z 0 for a masked transform translated by 5 and Z 5 for the same visible transform. Both are pinned, as are empty scenes and the fallback when the named subtree contains no triangles. Scratch controls are under `ai-tests/physics-tests/water-client`.

## Results

- Opt-in Windows CTest passed 14/14. The isolated Windows headless suite also ran the new client fixtures with Bullet package discovery disabled. No Bullet input was found in the standalone compile, archive or link read logs.
- `jolt-runtime-r8urnto7` passed graphical New Game, SQLite resume and the dedicated movement and animation run against the isolated server. `jolt-runtime-9o7q94mj` passed the second loopback against the opt-in server. The client logged cylinder hits with 184 bodies. These runs exercise the development client with legacy graphical work still present. The separate synthetic prediction checks had zero corrections across the tested rates and delays.
- The MSVC maps for the shared Jolt and standalone servers respectively contained 106 Jolt objects each, 16,084 and 16,112 Jolt entries, and zero BulletCollision or LinearMath objects. The desktop linked 106 Jolt, 60 BulletCollision and 5 LinearMath objects, with 6,177 BulletCollision and 579 LinearMath entries. The staged imports and process samples found no Bullet DLLs. Static linkage is still present on desktop.
- Direct unresolved Bullet symbols in mapped desktop objects include bulletnifloader (47), bulletshape (60), navigation (1), contacttestwrapper (2), heightfield (5), movementsolver (1), mtphysics (4), object (4), physicssystem (27), projectile (20) and trace (1). The scene visitor no longer contributes direct references from bulletshapemanager. The desktop still constructs native shapes through that manager. Inline code and wrapper dependencies extend beyond the symbol counts.
- Strict differential `physics-jolt-r6qk0fh6` exited 1. Movement matched 22/24. Stairs differ at tick 24, support at tick 25. Seam support differs at tick 32 even with zero position error. The small stair, tangent and seam probes remain red. All 12 interaction targets and 313 center rays match. Radius 8 still differs on three targets (probes 481437, 113846, 113980) and two distances. The Guild rug suite passed, including departure, next obstacle, jumping, landing, step-on and recovery. No new contact policy was applied.
- Synthetic physics passed. Both installed physics runs passed jump and landing then failed headwind. The original terrain gate still fails 4/4 synthetic and 2,420/4,096 installed rays. Changes versus each respective client and server baseline were zero for rays and radius 8.
- Restored both shared switches to OFF and removed the map hook from the shared cache. CTest passed 12/12. Frozen Bullet baseline `physics-baseline-fsf7miun` passed. Strict upstream `physics-baseline-0klkhk3_` exited 1 on the pre-existing stairs, seam and storm cases. Both sorted control terrain reports matched the original Phase 5 captures. Bullet control `jolt-runtime-2x5vv42e` passed New Game, resume, network movement and animation including runback. Dedicated logs on both backends and the previous control still report MWScript errors for expelledmg, galbedirscript and ajirareports. Script correctness is outside the movement and animation smoke test. No scripts were changed.
- Ubuntu under WSL rebuilt the four Jolt adapter/provider objects and ran the focused scene/handle/actor executable. A second executable linked the real provider, geometry, log and Jolt sources and ran `verifyClientQueries()` from the test suite. Both passed without a Bullet DLL or shared object. The second executable uses section garbage collection and an isolated test entry point. A full Linux SDK, desktop or dedicated application build and multi-peer latency tests were not verified.

## Reproduce

Use the [Phase 7d map hook and Visual Studio setup](physics-server-isolation.md). Run from the checkout. Keep separate link map destinations because the shared control has the same executable name as the isolated server. The build directory must be fresh or the target must actually relink to generate a new map. The following uses the local profiles and fixtures from this checkout. Substitute newly generated fixture folders if needed. Inspect individual exit codes, including the expected nonzero comparisons. Logs from this run are under `ai-tests/physics-tests/client-f-*`.

```powershell
$p = 'apps/numidium_server/physicsparity'
$data = 'C:\Steam\steamapps\common\Morrowind\Data Files'
$bin = 'build/msvc2026-x64/RelWithDebInfo'
$ded = 'ai-tests/jolt-headless/RelWithDebInfo'
$t = 'ai-tests/physics-tests'
(Get-Content -Raw "$t/map-audit.cmake").Replace('/${app}.map','/standalone-${app}.map') | Set-Content "$t/map-isolated.cmake"
cmake --preset msvc2026-x64 -B ai-tests/jolt-headless -DCMAKE_PROJECT_Numidium_INCLUDE="$PWD/ai-tests/physics-tests/map-isolated.cmake" -DNUMIDIUM_JOLT_ONLY_SERVER=ON -DCMAKE_DISABLE_FIND_PACKAGE_Bullet=TRUE -DBUILD_NUMIDIUM=OFF -DBUILD_LAUNCHER=OFF -DBUILD_WIZARD=OFF -DBUILD_MWINIIMPORTER=OFF -DBUILD_OPENCS=OFF -DBUILD_ESSIMPORTER=OFF -DBUILD_BSATOOL=OFF -DBUILD_ESMTOOL=OFF -DBUILD_NIFTEST=OFF -DBUILD_NAVMESHTOOL=OFF -DBUILD_BULLETOBJECTTOOL=OFF -DBUILD_TESTING=OFF
cmake --build ai-tests/jolt-headless --config RelWithDebInfo --target numidium-server numidium-physics-headless --parallel 3
cmake --preset msvc2026-x64 -DNUMIDIUM_BUILD_JOLT_RUNTIME=ON -DNUMIDIUM_BUILD_JOLT_TESTS=ON -DCMAKE_PROJECT_Numidium_INCLUDE="$PWD/ai-tests/physics-tests/map-audit.cmake"
cmake --build --preset relwithdebinfo --target numidium-jolt-client numidium-jolt-server numidium-physics-jolt numidium-server-test numidium-physics-native numidium numidium-server --parallel 2
ctest --preset relwithdebinfo --output-on-failure
python -B "$p/audit_link.py" "$ded/numidium-server.exe" "$t/standalone-numidium-server.map" --isolated
foreach ($app in 'numidium-jolt-client','numidium-jolt-server') {
    python -B "$p/audit_link.py" "$bin/$app.exe" "$t/$app.map"
}
python -B "$p/runtime_smoke.py" --data $data --server "$ded/numidium-server.exe"
python -B "$p/runtime_smoke.py" --data $data --only loopback
python -B "$p/differential.py" --data $data
Push-Location $t
& ../jolt-headless/RelWithDebInfo/numidium-physics-headless.exe
$q = '../../build/msvc2026-x64/RelWithDebInfo/numidium-physics-jolt.exe'
foreach ($mode in '--runtime','--prediction','--physics','--probes','--terrain') { & $q $mode }
& $q --probes ../jolt-runtime-r8urnto7/server.cfg
& $q --terrain ../physics-baseline-o1ofiswx/seyda.cfg
foreach ($cell in 'census','seyda') {
    & $q --probes "../physics-jolt-44e8ra0k/$cell.cfg"
    & $q --physics "../physics-jolt-rdv6hjjv/$cell.cfg"
}
Pop-Location
cmake --preset msvc2026-x64 -UCMAKE_PROJECT_Numidium_INCLUDE -UNUMIDIUM_JOLT_ONLY_SERVER -UNUMIDIUM_BUILD_JOLT_RUNTIME -UNUMIDIUM_BUILD_JOLT_TESTS
cmake --build --preset relwithdebinfo --target numidium numidium-server numidium-server-test numidium-physics-native --parallel 2
ctest --preset relwithdebinfo --output-on-failure
python -B "$p/baseline.py" --data $data
python -B "$p/baseline.py" --data $data --strict
Push-Location $t
& ../../build/msvc2026-x64/RelWithDebInfo/numidium-server-test.exe --physics-terrain
& ../../build/msvc2026-x64/RelWithDebInfo/numidium-server-test.exe --physics-terrain ../physics-baseline-o1ofiswx/seyda.cfg
Pop-Location
python -B "$p/runtime_smoke.py" --data $data --bullet
wsl.exe -d Ubuntu --exec sh -c 'set -e; cd ai-tests/jolt-linux-check/standalone; export TMPDIR=$PWD/../tmp; export PATH=$PWD/sdk/usr/bin:$PATH; export LD_LIBRARY_PATH=$PWD/sdk/usr/lib/x86_64-linux-gnu; cmake -S . -B b -G Ninja -DCMAKE_BUILD_TYPE=Release "-DCMAKE_CXX_FLAGS_RELEASE=-O1 -DNDEBUG" > config.log 2>&1 || { tail -12 config.log; exit 1; }; cmake --build b --target check clientcheck --parallel 6 > client-build.log 2>&1 || { tail -12 client-build.log; exit 1; }; ldd b/clientcheck | grep -Ei "osg|bullet|not found"; b/check; b/clientcheck'
```

## Next testable change

Build a worker fixture around the existing `ActorTracer` and `ActorConvexCallback` before changing movement dispatch. Capture an ignored self, an overlapping actor moving toward and away, an oriented non-square box, an excluded actor with a wall behind, a short support sweep and a projectile crossing the sweep. Pin the signed normal test, contact point, fraction, standing identity and projectile side effects. Include the case with a moved or removed owner between jobs.

Then publish a read-only per-step view of synchronized poses, masks and placement identities at the scheduler barrier, holding owners alive for that step. Resolve contacts using that view. Implement the oriented cast and candidate filtering inside the Jolt query before closest-hit selection. Preserve overlapping actors' horizontal correction, support casts, overlap recovery, water departure and hit notifications. Route `ActorWorld::sweep`, trace-down, water-surface checks and unstuck through the tested adapter. Do not read the game-thread map from workers or retry a miss with Bullet.

The remaining desktop isolation work includes projectile simulation, native ownership in the scheduler and debug drawing, the shape manager and animated instances, physical heightfield wrappers and navigation bounds. The standalone server option excludes desktop dependencies and is not a valid desktop build switch. Re-audit the actual client map and compiler inputs after isolating those systems. Keep the Bullet control and strict checks until the open parity failures are resolved.
