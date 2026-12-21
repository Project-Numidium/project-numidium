# Phase 7d — isolate the dedicated runtime

Work on `migrate-to-jolt` from `c534a8d379`. No default, character solver, terrain, network cadence, tolerances or contact policy changed. Keep the separate comparison build for upstream and Bullet.

## Windows dependency audit

The original opt-in client linked 60 BulletCollision and 5 LinearMath archive members. The original opt-in server linked 59 and 5. Neither imported a Bullet DLL. MSVC maps gave 6,175 and 6,158 BulletCollision entries respectively, and 579 LinearMath entries each. A scan of undefined COFF symbols against those map definitions found the following direct references in mapped engine objects. Counts are unique undefined symbol names per object, including allocator references. Inline code and callers of wrappers are additional dependencies.

| Engine object | Referenced Bullet symbols | System |
|---|---:|---|
| components/scene | 38 | Server scene, bounds, actor targeting, contact and visual queries |
| components/navigation | 1 | Legacy placement and tile bounds |
| components/bulletnifloader | 47 | Native geometry construction |
| components/bulletshape | 60 | Shape ownership and scaling |
| components/bulletshapemanager | 20 | Native shape caching |
| client/physicssystem | 27 | Graphical world, queries and water |
| client/projectile | 20 | Projectile collision |
| client/heightfield | 5 | Graphical terrain |
| client/mtphysics | 4 | Worker scheduling and callbacks |
| client/object | 4 | Mutable graphical placements |
| client/contacttestwrapper | 2 | Contact processing |
| client/movementsolver and trace | 1 each | Graphical actor sweeps |

The isolated build excludes the native scene, loader, helpers, shapes, navigation adapter and conversion overloads. `providerscene.cpp` maintains append-only scene handles and separate placement IDs. It uses the provider for both physical and lazy visual queries. It passes indexed geometry, scaled child transforms, terrain and procedural box triangles to Recast, holding the settled navigation pose and bounds during motion. Actor targeting retains analytic initial overlap and uses a Jolt transformed shape for the remaining ray, sphere or capsule trace. Authored local bounds include the center-of-mass offset. Missing provider initialization fails explicitly.

The graphical character scheduler, actor and projectile callbacks, legacy water and heightfield objects, resource instances, mutable animation source, debug drawing, and filtered physical rays still depend on Bullet. Camera and gameplay consumers include callers that do not mention native symbols. The graphical Luau visual ray uses the renderer. Do not route the filtered physical ray through the unfiltered world cast. Graphical objects currently share a sentinel placement ID in the provider and the actor filter also excludes the player. The next desktop change needs real local identities, actor and collision-mask coverage, and tests for ignore, disable, remove and transformed objects. Keep these identities distinct from network IDs.

## Reproduce on Windows

Use a clean dedicated build directory, the Windows preset and a Visual Studio shell with dumpbin on PATH. Generate the small map hook under ai-tests before configuring. `BUILD_TESTING=OFF` is limited to the standalone configuration because the comparison tests themselves compile Bullet. The explicit headless test target runs the Jolt query, runtime and shared server physics checks including navigation and prediction. Run the comparison suites separately.

```powershell
$data = 'C:\Steam\steamapps\common\Morrowind\Data Files'
$p = 'apps/numidium_server/physicsparity'
$bin = 'build/msvc2026-x64/RelWithDebInfo'
$dedicated = 'ai-tests/jolt-headless/RelWithDebInfo'
New-Item -Force -ItemType Directory ai-tests/physics-tests | Out-Null
@'
function(audit_maps)
    foreach(app IN ITEMS numidium-jolt-client numidium-jolt-server numidium-server)
        if(TARGET ${app})
            target_link_options(${app} PRIVATE "/MAP:${CMAKE_SOURCE_DIR}/ai-tests/physics-tests/${app}.map" /VERBOSE:LIB)
        endif()
    endforeach()
endfunction()
cmake_language(DEFER CALL audit_maps)
'@ | Set-Content ai-tests/physics-tests/map-audit.cmake
cmake --preset msvc2026-x64 -B ai-tests/jolt-headless -DCMAKE_PROJECT_Numidium_INCLUDE="$PWD/ai-tests/physics-tests/map-audit.cmake" -DNUMIDIUM_JOLT_ONLY_SERVER=ON -DCMAKE_DISABLE_FIND_PACKAGE_Bullet=TRUE -DBUILD_NUMIDIUM=OFF -DBUILD_LAUNCHER=OFF -DBUILD_WIZARD=OFF -DBUILD_MWINIIMPORTER=OFF -DBUILD_OPENCS=OFF -DBUILD_ESSIMPORTER=OFF -DBUILD_BSATOOL=OFF -DBUILD_ESMTOOL=OFF -DBUILD_NIFTEST=OFF -DBUILD_NAVMESHTOOL=OFF -DBUILD_BULLETOBJECTTOOL=OFF -DBUILD_TESTING=OFF
cmake --build ai-tests/jolt-headless --config RelWithDebInfo --target numidium-server numidium-physics-headless --parallel 3
python -B "$p/audit_link.py" "$dedicated/numidium-server.exe" ai-tests/physics-tests/numidium-server.map --isolated
Push-Location ai-tests/physics-tests
& ../jolt-headless/RelWithDebInfo/numidium-physics-headless.exe
Pop-Location

cmake --preset msvc2026-x64 -DNUMIDIUM_BUILD_JOLT_RUNTIME=ON -DNUMIDIUM_BUILD_JOLT_TESTS=ON -DCMAKE_PROJECT_Numidium_INCLUDE="$PWD/ai-tests/physics-tests/map-audit.cmake"
cmake --build --preset relwithdebinfo --target numidium-jolt-client numidium-jolt-server numidium-physics-jolt numidium-server-test numidium-physics-native --parallel 2
ctest --preset relwithdebinfo --output-on-failure
foreach ($app in 'numidium-jolt-server','numidium-jolt-client') {
    python -B "$p/audit_link.py" "$bin/$app.exe" "ai-tests/physics-tests/$app.map"
}
python -B "$p/runtime_smoke.py" --data $data --server "$dedicated/numidium-server.exe"
python -B "$p/runtime_smoke.py" --data $data --only loopback
python -B "$p/differential.py" --data $data
Push-Location ai-tests/physics-tests
$exe = '../../build/msvc2026-x64/RelWithDebInfo/numidium-physics-jolt.exe'
& $exe --runtime
& $exe --prediction
& $exe --physics
& $exe --probes
& $exe --probes ../jolt-runtime-eilknq69/server.cfg
foreach ($cell in 'census','seyda') {
    & $exe --probes "../physics-jolt-6o7quuzn/$cell.cfg"
}
& $exe --terrain
& $exe --terrain ../physics-baseline-6ywxgb8d/seyda.cfg
Pop-Location

cmake --preset msvc2026-x64 -UCMAKE_PROJECT_Numidium_INCLUDE -UNUMIDIUM_JOLT_ONLY_SERVER -UNUMIDIUM_BUILD_JOLT_RUNTIME -UNUMIDIUM_BUILD_JOLT_TESTS
cmake --build --preset relwithdebinfo --target numidium numidium-server numidium-server-test numidium-physics-native --parallel 2
ctest --preset relwithdebinfo --output-on-failure
python -B "$p/runtime_smoke.py" --data $data --bullet
python -B "$p/baseline.py" --data $data
python -B "$p/baseline.py" --data $data --strict
```

The config examples use this checkout's generated fixture directories. Substitute the fresh artifact paths printed by the commands on a new machine. Inspect each exit code. The strict, differential, terrain and mismatch probes intentionally continue to report failures.

## Measured results

The provider object is linked directly into both opt-in entry points. The static control scene is left unselected. The desktop no longer selects components/scene but still selects the other four shared objects above via graphical dependencies. The new desktop map has 60 BulletCollision members (6,177 entries) and five LinearMath members (579 entries). Both dedicated maps have zero entries for either library. All three maps have 106 Jolt members. The shared development linker still searches the SDK libraries. Only the standalone configuration removes that build dependency.

The isolated Windows build at `ai-tests/jolt-headless` did not call find_package for Bullet. CMake reported the disable flag unused, as expected. The map audit checked 21 compiler, 19 archive and two link read logs with no Bullet inputs. Recursive dumpbin checks of staged PE imports found no Bullet DLLs in 30 client images or 14 images per server. Filtered live process samples are in `ai-tests/physics-tests/map1-modules.json`. These measurements do not imply SDK removal. The host's shared vcpkg installation still contains Bullet.

- The provider scene passed graphical New Game, save, resume and dedicated loopback in `jolt-runtime-qm_9icjn` with the isolated server, and dedicated loopback in `jolt-runtime-u_04z80e` with the shared-build Jolt server. Both network logs contain runback and ANIMATION_PASSED. The client reported cylinder hits in a 119-body scene, both servers in 117-body scenes. Each dedicated process sample had 52 modules. No sampled process loaded a Bullet DLL. The smoke logs also contain MWScript errors, so this is not a full scripting or gameplay pass.
- Standalone server physics exited 0, including synthetic prediction at 15–240 FPS, delayed snapshots and navigation. The shared opt-in CTest run passed 14/14. The normal Bullet CTest run passed 12/12. Normal graphical New Game, resume and network animation passed in `jolt-runtime-0rkrkhxs`.
- Frozen baseline `physics-baseline-6ywxgb8d` exited 0. Strict `physics-baseline-4poz19ku` exited 1 with the existing stairs, seam and headwind differences. Terrain checks exited 1 with 4/4 synthetic and 2,420/4,096 installed ray mismatches, unchanged on both sides. No new radius-8 terrain differences. The two installed physics runs passed jumping and landing and still failed the headwind assertion.
- Unchanged differential `physics-jolt-0xe3qef9` exited 1. It matched 22/24 movement cases, 12/12 interaction targets and 313/313 center-ray results. Three radius-8 target and two distance differences remain. The Guild rug, prediction, runtime and synthetic physics probes passed. See `ai-tests/physics-tests/isor-*` and `map1-*`.
- Ubuntu under WSL compiled and linked the pinned Jolt library, scene, geometry and actor sweep code. The standalone executable passed the existing verifyJoltQueries fixture and actor casts. The separate runtime adapter also compiled. The scratch fixture uses section garbage collection and does not exercise the full game, server, network or navigation stack. CMake 3.28, Ninja, OSG and related Ubuntu packages were extracted locally under ai-tests. No Linux game SDK or full Linux game/server run was verified. Re-run the local fixture with the following command from the checkout.

```powershell
wsl.exe -d Ubuntu --exec sh -c 'set -e; cd ai-tests/jolt-linux-check/standalone; export TMPDIR=$PWD/../tmp; export PATH=$PWD/sdk/usr/bin:$PATH; export LD_LIBRARY_PATH=$PWD/sdk/usr/lib/x86_64-linux-gnu; cmake -S . -B b -G Ninja -DCMAKE_BUILD_TYPE=Release "-DCMAKE_CXX_FLAGS_RELEASE=-O1 -DNDEBUG" > config.log 2>&1 || { tail -12 config.log; exit 1; }; cmake --build b --target check --parallel 6 > build.log 2>&1 || { tail -12 build.log; exit 1; }; ldd b/check | grep -Ei "osg|bullet|not found"; b/check'
```
