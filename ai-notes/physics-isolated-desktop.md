# Isolated Jolt desktop and server

Continuation of `a16c271dfc` on `migrate-to-jolt`. The development default stays on the frozen Bullet control. Use a separate build directory. In the isolated configuration both applications have their normal executable names. There is no runtime retry on a different physics library.

## Implementation

1. `2cc74ed977` separates game references, interpolation and lifetime identity in `PtrHolder` from native object storage. A replacement game reference retains its owner identity. A replacement object at the same address receives a new identity. Projectile filters use owner IDs and completed hits resolve through the placement table. These identities are local to the process and never saved or sent.
2. The graphical shape manager shares the content cache and NIF importer with the server. A loader supplied by the desktop handles scene-graph templates and preserves the SpeedTree exclusion. Instances share indexed triangles and copy animation bindings for moving parts. Loading a shape warms the immutable cache. Per-placement transforms and animated state belong to live instances.
3. The isolated scheduler keeps worker barriers, movement jobs and line-of-sight requests. It publishes query poses and omits native broadphase registration. The shared character algorithm, step rules, projectile notification logic and support tests are unchanged. Collision recovery accumulates double-precision vectors using OSG. The isolated build requires an installed Jolt provider.
4. The placement supplies the solid and avoidance views for Recast, including independent identities, animated child transforms, scale and transformed bounds. The graphical heightfield retains its land data. The existing graphical ray and hull surfaces and separate server mesh stay intact.
5. The diagnostic overlay traverses active Jolt leaf shapes, draws transformed triangles, water and recent contact normals, and skips the duplicate terrain ray proxy. The isolated query profiler reports aggregate cast count and mean time. The geometry test exercises scaled children, AvoidNode, cache independence, updated navigation bounds and enabled, disabled and removed wireframes.
6. `NUMIDIUM_JOLT_ONLY_DESKTOP=ON` links the standard game and server to the provider scene. Use `--isolated` for the real game smoke script. The optional `standing.py --worker` argument adds the isolated graphical solver alongside the original strict controls.

## Evidence and gate status

- Windows implementation checkpoints are `2cc74ed977` for ownership, `64e01bc987` for resources, navigation and diagnostic geometry, and `8f2c8c6962` for the isolated apps and graphical replay. The isolated build used new outputs under `ai-tests/jolt-desktop`. Bullet package lookup was disabled. Bullet remained available elsewhere for the separate control. No SDK was uninstalled.
- The standard isolated client and server link maps each contain 106 Jolt objects and **zero** BulletCollision or LinearMath objects. They contain 16054 and 16097 Jolt map entries respectively. No Bullet import appeared in 30 client or 14 server staged PE images. Final input tracking across the isolated directory found no Bullet reads in 21 compiler, 23 archiver and 4 linker logs. A separate command and header search and live module sampling agreed. See `ai-tests/physics-tests/desk-final-*-audit.log` and `desk-modules.json`.
- Headless fixtures passed. Comparison CTest passed 15/15 and restored default CTest passed 12/12 twice. MSVC initially failed an incremental native control link with LNK1163. A nonincremental relink succeeded, and the ordinary restored preset built again successfully. Focused WSL tests passed including the new graphical fixture. Unchanged runtime, prediction (zero corrections), synthetic server physics and Guild rug checks passed. No new Bullet regression in `physics-baseline-xs1xbt7t`. The default private, resume and dedicated smoke passed in `jolt-runtime-3hkp0sdi`. The independent upstream run `physics-baseline-uhgr_8je` still fails on stairs, seam and storm.
- Both fresh isolated profiles `jolt-runtime-gyh28mba` and `jolt-runtime-7s_i56iv` passed New Game, SQLite resume, pause menu and dedicated loopback including runback animation. Captured Jolt cylinder hits in the private server, network client and dedicated server. Neither earlier intermittent UI failure reproduced here. The earlier gesture assertion checks four conditions together at frame 13 after Stop at frame 9. The menu assertion checks visibility, input and pause at frame 48 after the gamepad event at frame 44. The prior logs do not identify a failing subcondition or prove a physics cause. Keep them open as intermittent. No edits to either test.
- These checks cover one real network peer and the direct graphical solver. The live v2 movement path still uses world casts. Full Linux app builds, multi-peer testing, live combat, every animation asset and a visual inspection of the debug overlay remain unverified.

### Gameplay impact

1. **Stairs.** In `physics-jolt-inqll93h`, 22/24 movement scenarios match. Both sides climb all four steps and remain grounded. At ticks 24, 52, 81 and 110 the Jolt feet are one 16-unit step higher for one tick (about 17 ms). After 120 ticks both are at Z 65. Jolt is 1.866668 units ahead horizontally. The gap does not grow on subsequent steps. In the isolated riser probe the native upward sweep reports the side at fraction zero with an almost horizontal normal. Jolt permits tangential upward travel. This can change stepping cadence and exact position.
2. **Standing identity.** In `standing-ot_ay_57` the isolated solver, comparison solver and shared Jolt replay agree with each other. Poses on the moving seam agree with both controls. Post-move owner differs on ticks 30, 34, 36, 38, 39 and 40. This can affect an exact floor trigger without a visible movement difference. The separate support probe first differs on tick 32. All 15 stationary physical observations match. The current v2 GetStandingPC handler independently reports both floors on 9/15 observations because it tests proximity and height. Neither failure is waived.
3. **Wide sweeps.** All 12 interaction targets and 313 radius-zero cell queries agree. Radius 8 changes three targets (481437, 113846, 113980) and two distances. The interior case is a near tie between scenery surfaces. The two exterior probes start in contact with nearby geometry and Jolt reports an immediate obstruction. Morrowind melee uses this radius in `morrowind/targeting.lua` and rejects non-actor hits in `morrowind/combat.lua`. An attack close to geometry might be blocked differently. These vertical probes do not demonstrate a missed melee attack or establish a gameplay error rate. Touch spells use a ray, moving projectiles use radius 1, and the graphical camera uses 5 and 10.
4. **Existing differences.** The installed speed tests pass jump and landing but lack headwind slowdown. The original terrain disagreement is 4/4 synthetic and 2420/4096 installed radius-zero queries. Radius 8 terrain agrees. No client or server changes against their own frozen surfaces. Neither disagreement is new.
5. **Timing.** One 6360-sample controlled run measured median/p95/p99 solver times of 3300/19300/66000 ns on the Bullet control and 1200/5400/14500 ns on Jolt. Game FPS and full performance acceptance still require separate measurements.

Keep the default and removal gates closed. Next reproduce the exterior start contacts with radius-eight eye-height melee traces, an actor behind the obstacle and recorded actor versus scenery outcomes. Check the tangent riser at adjacent representable positions and verify the standing object on both sides of the moving seam before adopting any tie or initial-contact policy. Keep terrain unification and v2 script changes separate. Do not infer an intended policy from equivalent final poses.

## Reproduction

From the repository root in VS 2026 x64 PowerShell with the local SDK, dumpbin, the Phase 0 test driver worktree and Morrowind data. The map hook is only for auditing. Configure in a new empty dedicated directory to avoid unrelated tracking logs. The standard preset is restored at the end. Keep the strict exit codes separate from regression checks.

```powershell
$p = 'apps/numidium_server/physicsparity'
$t = 'ai-tests/physics-tests'
$bin = 'ai-tests/jolt-desktop/RelWithDebInfo'
$data = 'C:\Steam\steamapps\common\Morrowind\Data Files'
New-Item -ItemType Directory -Force $t | Out-Null
@'
function(audit_desktop_maps)
    foreach(app IN ITEMS numidium numidium-server)
        target_link_options(${app} PRIVATE "/MAP:${CMAKE_SOURCE_DIR}/ai-tests/physics-tests/desktop-${app}.map" /VERBOSE:LIB)
    endforeach()
endfunction()
cmake_language(DEFER CALL audit_desktop_maps)
'@ | Set-Content "$t/map-desktop.cmake"
cmake --preset msvc2026-x64 -B ai-tests/jolt-desktop -DCMAKE_PROJECT_Numidium_INCLUDE="$PWD/ai-tests/physics-tests/map-desktop.cmake" -DNUMIDIUM_JOLT_ONLY_DESKTOP=ON -DCMAKE_DISABLE_FIND_PACKAGE_Bullet=TRUE -DBUILD_NUMIDIUM=ON -DBUILD_NUMIDIUM_SERVER=ON -DBUILD_LAUNCHER=OFF -DBUILD_WIZARD=OFF -DBUILD_MWINIIMPORTER=OFF -DBUILD_OPENCS=OFF -DBUILD_ESSIMPORTER=OFF -DBUILD_BSATOOL=OFF -DBUILD_ESMTOOL=OFF -DBUILD_NIFTEST=OFF -DBUILD_NAVMESHTOOL=OFF -DBUILD_BULLETOBJECTTOOL=OFF -DBUILD_TESTING=OFF
cmake --build ai-tests/jolt-desktop --config RelWithDebInfo --target numidium numidium-server numidium-physics-headless numidium-physics-worker --parallel 3 -- /p:CL_MPCount=6 /p:UseMultiToolTask=true /p:EnforceProcessCountAcrossBuilds=true
foreach ($name in 'numidium','numidium-server') {
    python -B "$p/audit_link.py" "$bin/$name.exe" "$t/desktop-$name.map" --consumers --isolated
}
Push-Location $t
& "../../$bin/numidium-physics-headless.exe"
Pop-Location
python -B "$p/runtime_smoke.py" --data $data --isolated --build $bin

cmake --preset msvc2026-x64 -DNUMIDIUM_BUILD_JOLT_TESTS=ON
cmake --build --preset relwithdebinfo --target numidium-physics-worker numidium-physics-jolt numidium-physics-native numidium-server-test numidium numidium-server --parallel 2 -- /p:LinkIncremental=false
ctest --preset relwithdebinfo --output-on-failure
python -B "$p/standing.py" --jolt --worker "$bin/numidium-physics-worker.exe"
python -B "$p/differential.py" --data $data
cmake --preset msvc2026-x64 -UCMAKE_PROJECT_Numidium_INCLUDE -UNUMIDIUM_JOLT_ONLY_SERVER -UNUMIDIUM_BUILD_JOLT_RUNTIME -UNUMIDIUM_BUILD_JOLT_TESTS
cmake --build --preset relwithdebinfo --target numidium numidium-server numidium-server-test numidium-physics-native --parallel 2
ctest --preset relwithdebinfo --output-on-failure
python -B "$p/baseline.py" --data $data
python -B "$p/baseline.py" --data $data --strict
python -B "$p/runtime_smoke.py" --data $data --bullet
wsl.exe -d Ubuntu --exec sh -c 'set -e; cd ai-tests/jolt-linux-check/standalone; export TMPDIR=$PWD/../tmp; export PATH=$PWD/sdk/usr/bin:$PATH; export LD_LIBRARY_PATH=$PWD/sdk/usr/lib/x86_64-linux-gnu; cmake -S . -B b -G Ninja -DCMAKE_BUILD_TYPE=Release "-DCMAKE_CXX_FLAGS_RELEASE=-O1 -DNDEBUG" > config.log 2>&1 || { tail -12 config.log; exit 1; }; cmake --build b --target check clientcheck --parallel 2 > client-build.log 2>&1 || { grep -E "error:|FAILED:|undefined reference" client-build.log | head -8; exit 1; }; ldd b/clientcheck | grep -Ei "osg|bullet|not found"; b/check; b/clientcheck'
```

The installed cell, terrain, rug and prediction commands are in [the previous checkpoint](physics-worker-queries.md). The focused WSL harness uses its existing local SDK and defines NUMIDIUM_JOLT_ONLY on clientcheck. The two Linux binaries run the provider, handle and graphical query tests. They do not build the entire game.
