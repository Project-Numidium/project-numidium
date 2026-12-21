# Physics migration checkpoints

**Current state** — [Jolt cutover, gameplay evidence and remaining differences](physics-jolt-cutover.md). The game and dedicated server use Jolt exclusively. The earlier backend switches and build instructions below describe historical checkpoints.

Work is local to `migrate-to-jolt` in `OpenMW-Nox`. Use [the parity notes](physics-parity.md) for the separate, pinned OpenMW worktree, original Numidium recordings, game data, and exact acceptance criteria.

| Checkpoint | Scope | Evidence under ai-tests |
| --- | --- | --- |
| 94aa1c4ef8 | Fixed OpenMW and Numidium/Bullet traces | physics-baseline-9b3cfnmh and physics-baseline-erz5f8yf |
| 04204c9b19 | Common data and transient scene handles | physics-baseline-r2yvkbl5 |
| c23d5fbacb | Filtered casts, contacts, support and bounds | physics-baseline-qzp9vx20 |
| 0d79c1be04 | Indexed NIF geometry, immutable resource cache, shared scene and terrain data | physics-baseline-z8e4z6sb |
| 174d0dfecb | Provider handles in the shared custom solver | physics-baseline-o1ofiswx |

The normal Windows gate runs from the repository root in PowerShell.

```powershell
cmake --build --preset relwithdebinfo --target numidium-server-test numidium-physics-native numidium --parallel 2
ctest --preset relwithdebinfo --output-on-failure
python -B apps/numidium_server/physicsparity/baseline.py --data "C:\Steam\steamapps\common\Morrowind\Data Files"
python -B apps/numidium_server/physicsparity/baseline.py --data "C:\Steam\steamapps\common\Morrowind\Data Files" --strict
```

The regression gate requires two exact replays of every non-timing sample. Keep the original strict gate closed on stairs, seam support and storm slowdown. The client smoke uses the singleplayer fixture in scripts/test_inventory_ui.py with a fresh profile under ai-tests/physics-tests. Use a unique profile name on each rerun.

```powershell
Push-Location ai-tests/physics-tests
@'
from pathlib import Path
import sys
sys.path.insert(0, str(Path('../../scripts').resolve()))
from test_inventory_ui import run_game
profile = Path("new-profile").resolve()
profile.mkdir(exist_ok=False)
run_game(Path("../../build/msvc2026-x64/RelWithDebInfo/numidium.exe").resolve(),
         Path("C:/Steam/steamapps/common/Morrowind/Data Files"), profile, "singleplayer")
'@ | python -B -
Pop-Location
```

The preset disables the larger component suite. To run its unchanged 46 NIF tests offline on this checkout, use the local helper below saved as ai-tests/physics-tests/loader-tests.cmake. It adds one temporary build target, using GoogleTest bundled with the local yaml-cpp sources. The original loader and the new builder both passed all 46 tests. Remove only the temporary CMake variable after testing.

```cmake
function(add_physics_loader_tests)
    set(googletest "${CMAKE_SOURCE_DIR}/deps/sources/extern/yaml-cpp/test/gtest-1.11.0")
    add_executable(physics-loader-tests EXCLUDE_FROM_ALL
        apps/components_tests/nifloader/testbulletnifloader.cpp
        "${googletest}/googletest/src/gtest-all.cc"
        "${googletest}/googlemock/src/gmock-all.cc"
        "${googletest}/googlemock/src/gmock_main.cc")
    target_include_directories(physics-loader-tests PRIVATE
        "${googletest}/googletest" "${googletest}/googletest/include"
        "${googletest}/googlemock" "${googletest}/googlemock/include")
    target_link_libraries(physics-loader-tests PRIVATE components)
    target_compile_options(physics-loader-tests PRIVATE /bigobj /WX-)
endfunction()
cmake_language(DEFER CALL add_physics_loader_tests)
```

```powershell
cmake --preset msvc2026-x64 "-DCMAKE_PROJECT_Numidium_INCLUDE=$((Get-Location).Path.Replace('\','/'))/ai-tests/physics-tests/loader-tests.cmake"
cmake --build --preset relwithdebinfo --target physics-loader-tests --parallel 2 -- /nologo /verbosity:quiet
if ($LASTEXITCODE -ne 0) {exit $LASTEXITCODE}
Push-Location ai-tests/physics-tests
try { & ../../build/msvc2026-x64/RelWithDebInfo/physics-loader-tests.exe } finally { Pop-Location }
cmake --preset msvc2026-x64 -UCMAKE_PROJECT_Numidium_INCLUDE
```

## Compatibility boundaries

The normal NIF cache stores immutable source geometry. The existing Bullet adapters still own acceleration structures, native animated instances, and client non-NIF fallback conversion. The scene maps handles to placements only at the gameplay boundary. A ray hits either face with a normal opposing its direction. A stationary cast misses. Test for initial contact explicitly. Equal hit fractions preserve the current provider's ordering. The support query sweeps down, leaving slope classification to the custom solver.

The raw reference fixture deliberately has no scene handle table. Its support-probe IDs and the native standing-object column retain their original meanings. Do not synthesize a missing standing ID from a different probe.

## Phase 5 terrain decision

Terrain unification is explicitly deferred. Garet selected preservation of current behavior for the remainder of this migration. The original client and original server do not supply the same ray surface on nonplanar cells. A single shared ray result requires a decision about existing gameplay. The strict diagnostic is separate from the original Phase 0 checks. Both must be run.

From the checkout after building numidium-server-test, use the seyda.cfg generated by the baseline command. The following example uses the Phase 4 artifacts on this machine.

```powershell
Push-Location ai-tests/physics-tests
& ../../build/msvc2026-x64/RelWithDebInfo/numidium-server-test.exe --physics-terrain
& ../../build/msvc2026-x64/RelWithDebInfo/numidium-server-test.exe --physics-terrain ../physics-baseline-o1ofiswx/seyda.cfg
Pop-Location
```

Each command returned 1 twice. The traces under ai-tests/physics-tests/phase5-{synthetic,seyda}-{1,2}.log retain the results. The diagnostic compares the original client heightfield setup, the original server triangle construction from 55ff6542b1 and the migrated server scene on the same Bullet SDK. The installed run reads the actual LAND data and the terrain body produced by the normal server loader. It excludes water, placements and actors. Each vertical cast starts 256 units above the highest sample and ends 256 below the lowest.

| Input | Original ray differences over 0.1 units | Max distance error | Radius-8 sweep distance differences over 0.1 | New server regressions |
| --- | --- | --- | --- | --- |
| 65 by 65 grid with one raised vertex, four adjacent centers | 4 of 4 | 32 | 0 of 4 | 0 |
| Seyda Neen exterior (-2, -9), all quad centers | 2,420 of 4,096 | 116 | 0 of 4,096 | 0 |

The comparison of new to original server hits checks position, fraction, normal and placement ID exactly. At world XY (-11072, -72640), the native heightfield ray hit Z 100 and both server meshes hit Z 216. An isolated 3 by 3 experiment also differed off-center with the heightfield accelerator disabled. Removing the accelerator alone does not fix this. The native ray probe uses the same heightfield settings as OpenMW and Numidium. This direct collision probe does not measure how often players encounter the discrepancy. No movement or terrain policy was changed.

The temporary offline runner also passed 46 loader tests and 82 existing navigation tests (Recast builder, object, tile positions and tile cache). Its additional terrain experiment printed measurements only. The new permanent strict diagnostic fails on the measured disagreement. The CMake project include was removed from the preset cache after the run.

### Decision and resumption

Keep each provider's ray and sweep behavior independently. The server triangle mesh, native client heightfield and Recast terrain generator retain their own traversal and diagonal policies. A common ray surface would require a separate gameplay decision. Preserve both failing strict diagnostics and compare new implementations with their respective baselines.

### Phase 5 navigation

Recast now generates its original fixed-diagonal triangles directly from tile heights. Its tile shift is independent of the collision SDK. The offline navigation and NIF helper passed 129 tests before and after this conversion. All 26 measured grid output lines matched in order, including eight triangle records. The original and converted logs are ai-tests/physics-tests/nav5-tests.log and nav5a-tests.log.

The temporary helper is ai-tests/physics-tests/navigation-tests.cmake. It adds the Recast builder, object, tile position, tile cache and isolated terrain experiments to the loader test procedure above. Run the helper from ai-tests/physics-tests. The strict installed terrain fixture is still a separate command and intentionally remains a failing check.

### Phase 5 client and tool checkpoint

Recast reads indexed source geometry, placement poses and child transforms. The adapter retains ownership of the instance for procedural triangle fallback, live scale and bounds. The client world now asks physics for door connection points, collision reports, shape preloading, navigation objects and debug drawing. The GUI requests profile text. The offline generator uses the same navigation view and an isolated loader. Native client scheduling, projectiles and contact handling are still implemented in MWPhysics. The server Scene implementation and the legacy native inspection tool are also still Bullet implementations. A production backend selection needs equivalents for those paths.

With the temporary project include set to ai-tests/physics-tests/navigation-full.cmake, build the targets physics-loader-tests, numidium-server-test, numidium-physics-native, numidium and numidium-navmeshtool. The extended offline suite passed 197 checks including the navigator integration cases. CTest passed 12/12. The repeated installed baseline is ai-tests/physics-baseline-a7txx850. Both strict terrain commands still return 1 with matching original discrepancies and zero new server errors. scripts/test_inventory_ui.py run_game in singleplayer mode passed New Game and resume using the tool5-client scratch profile.

From ai-tests/physics-tests the offline command below generated 19 of 19 tiles, inserting 12 in a fresh database. The isolated tool5-nav/numidium.cfg points user-data to tool5-nav/userdata, with the same resources and Morrowind data, archive and content as the client profile.

```powershell
& ../../build/msvc2026-x64/RelWithDebInfo/numidium-navmeshtool.exe --replace=config --config (Resolve-Path tool5-nav) --process-interior-cells --threads 2 --worldspace-filter ".*[Cc]ensus.*"
```

### Experimental Jolt comparison and failed gate

The production client and server still use Bullet. Phase 6 has a standalone comparison provider for physical queries. It has no dynamics step, visual interaction mesh selection, production scheduler, animated child updates or backend selection in a live session. The installed test uses the server's normal ESM and NIF loaders and a separate Bullet world for comparison. The adapter uses Z-up game units, double-precision Jolt positions, upright cylinder and capsule conversion, local body handles, placement filtering and a static broadphase. All movement goes through the existing SweepWorld and moveCharacter implementation. This is early Phase 7 evidence. Full Phase 6 initialization, live multiplayer testing, Linux, and the cutover are outstanding.

The optional recipe in extern/jolt.cmake pins upstream Jolt Physics 5.3.0 at 0373ec0dd762e4bc2f6acdb08371ee84fa23c6db with archive SHA-256 ec430bd1d69ea5c81c1d62cf391a4c4d31bdad839aac9c64ea12b3c3782ec75c. It uses the matching zip in deps/sources when present. Otherwise it fetches the verified archive on opt-in. The dependency uses dynamic MSVC CRT, RTTI and exceptions, with optional advanced x86 instructions and interprocedural optimization disabled. Debug keeps the upstream profiling facilities. The Windows build used Visual Studio 2026 x64 RelWithDebInfo. The normal preset needs no Jolt download.

Run from the checkout root with the server and tests enabled and the pinned reference built as described above.

```powershell
cmake --preset msvc2026-x64 -DNUMIDIUM_BUILD_JOLT_TESTS=ON
cmake --build --preset relwithdebinfo --target numidium-physics-jolt numidium-server-test numidium-physics-native numidium --parallel 2
python -B apps/numidium_server/physicsparity/differential.py --data "C:\Steam\steamapps\common\Morrowind\Data Files"
cmake --preset msvc2026-x64 -UNUMIDIUM_BUILD_JOLT_TESTS
ctest --preset relwithdebinfo --output-on-failure
python -B apps/numidium_server/physicsparity/baseline.py --data "C:\Steam\steamapps\common\Morrowind\Data Files"
python -B apps/numidium_server/physicsparity/baseline.py --data "C:\Steam\steamapps\common\Morrowind\Data Files" --strict
```

The differential command returned 1. Logs and traces are in ai-tests/physics-jolt-lv0gt_04 and ai-tests/physics-tests/jolt-final.log. The script checks the frozen server and interaction digests first, checks repeatability separately for Jolt, then compares providers. All 12 geometric interaction targets matched. All 6,360 Jolt ticks repeated exactly outside timing. The raw server fixture lacks standing handles, so the cross-provider check compares support probe IDs and reports standing as unavailable. Sustained displacement matched. Four of the 24 movement scenarios failed against Numidium/Bullet.

| Case | First failure | Maximum position error |
| --- | --- | ---: |
| Blocked doorway | Tick 43, opposite lateral corrections | 0.1508193 |
| Acute corner | Tick 44, XY (29.57158, 63.08199) vs (29.43021, 63.15028) | 0.4813411 |
| Seam | Tick 32, support placement 1 vs 2 | 0 |
| Stairs | Tick 24, Y/Z (39.8, 1) vs (41.66667, 17) | 16.10852 |

These differences are additional to the separate upstream gate. Neither the known OpenMW failures nor the terrain discrepancy are exceptions to the Jolt comparison. Solver-only median/p95/p99 in nanoseconds were 3400/15800/64000 for Bullet and 1400/4900/17700 for Jolt in this run. These timings exclude loading, probe logging and gameplay. They cannot establish full performance parity while paths differ.

Installed probes cast vertically through the center of each Bullet placement AABB, starting 128 units above and ending 128 below its bounds. Other placements can occlude the target. Two runs in each cell produced identical reports. All 313 ray results agreed on hit or miss, placement and distance within 0.1 units. Radius-8 sweeps agreed on hit or miss but failed the following checks. Counts can overlap.

| Cell | Bodies | Sweep target differences | Sweep errors over 0.1 units |
| --- | ---: | ---: | ---: |
| Census and Excise Office | 80 | 5 | 4 |
| Seyda Neen exterior (-2, -9) | 233 | 4 | 6 |

The first Jolt build failed six movement cases. Matching the box radius alone still failed six. Using full convex support with deepest contact also introduced grounding errors. On a wide box Jolt sometimes reported zero time of impact with one unit of clearance. An exact vertical cylinder calculation wholly over a horizontal box face resolved the diagonal and wall cases. Rejecting strictly endpoint-only box contact moved the first stair discrepancy from tick 23 to 24. Rejecting separating contacts and changing triangle edges reduced Census differences but increased exterior distance failures to 11 or 12. Those trial changes were discarded. See scratch logs jfirst, jbox, jdeep, jface, jedge and jsep under ai-tests/physics-tests.

Next isolate the upward, forward and downward sweeps on stair tick 24 with per-hit contact positions, normals and fractions. Compare both candidate supports at seam ticks 32 and 33. The recorded Bullet choice varies between equal-height surfaces. Preserve the existing support check. For installed initial overlaps start with Census placement 119628, where Jolt reports 119507 at fraction zero and Bullet reports 119628 at 0.386232, and exterior placement 113846, where Jolt reports 113825 at zero and Bullet reports 113846 at 0.344581. Do not enable a production Jolt path or remove the original terrain providers based on these results.

After rebuilding the pinned OpenMW fixture with the shared inputs, the non-strict baseline passed in ai-tests/physics-baseline-jtrwzj_x. The restored default preset passed 12 of 12 CTests and the isolated jolt6bullet-client profile passed New Game and resume. The strict run in ai-tests/physics-baseline-hwov2jj6 returned 1 for the original upstream differences. The synthetic and installed terrain checks both returned 1 with the same saved output and no new server errors.

### Phase 7 focused pass after 587d0a554f

The full gate in differential.py is unchanged. With the experimental preset enabled as above, run these additional diagnostics from the checkout root. Replace the scratch directory in the example with the path printed by the full comparison for another run.

```powershell
Push-Location ai-tests/physics-tests
$exe = "../../build/msvc2026-x64/RelWithDebInfo/numidium-physics-jolt.exe"
& $exe --probes
& $exe --probes ../physics-jolt-rj2tlcdn/census.cfg
& $exe --probes ../physics-jolt-rj2tlcdn/seyda.cfg
& $exe --prediction
Pop-Location
```

All three probe commands return 1 on the remaining differences. The prediction command returns 0. Reports are under ai-tests/physics-tests/phase7a-{motion,census,seyda,prediction,diff}.log. The full run in ai-tests/physics-jolt-rj2tlcdn returned 1. Each provider repeated all 6,360 samples exactly outside timing. All 12 interaction targets matched. Movement agreement increased from 20 to 22 of 24. All 313 installed ray comparisons still agree. Radius-8 target differences fell from nine to three, and distance discrepancies over 0.1 units fell from ten to two. No hit/miss differences. The solver-only median/p95/p99 times for this run in ns were 3400/16000/63600 for Bullet and 1000/3500/12000 for Jolt. These remain microbenchmarks on different contact paths.

**Changes confined to the opt-in provider**

- Map native Y to game Z with an exact basis for upright query shapes. A quaternion quarter-turn introduced enough numerical asymmetry to select the opposite jamb in the 30-unit opening. Both insertion orders and the original movement replay now agree.
- For overlapping cylindrical and upright box side faces, interpolate the axial contact from their inner half heights. The corner at tick 44 previously reported Z 1.04 on a tall wall while Bullet reported 69.14208. That triggered a false step. Both now report the high contact and the corner passes.
- Ignore a zero-time sphere contact only when the vector from the starting center to the actual scene contact points strictly away from travel. The chair probe over 119628 now reaches it after discarding the ceiling behind it. Entering and leaving controls pass. Rejecting parallel contacts as well caused seven target and eleven distance differences in the exterior alone. The strict separation rule retains two of each there.

**Reproductions that still fail**

- One stair riser is enough. The box is centered at (0,80,8) with half extents (80,24,8). A cylinder of radius 16 and height 120 sweeps from (0,40,61) to (0,40,95). Bullet reports a zero-fraction contact with normal Z about -4.44e-14. Jolt misses. At center Z 60 and 65 Bullet misses in both directions, at 61, 63 and 64 it blocks upward only, and at 62 downward only. A blanket tangent rule aligned positions but changed slope at tick 23 and support at 24. Full convex support and deepest-contact variants did not fix it. In the full run at tick 24 Bullet feet are at Y/Z 39.8/1, Jolt at 41.66667/17.
- Two adjacent equal-height boxes meet at Y 62. At Y 53.3333435 the support sweep from Z 61 to -3 hits both individually at 0.015625 in the Bullet trace, yet Bullet selects 1 and Jolt selects 2. Bullet switches from 2 to 1 and back across neighboring samples. The differing ticks are 32, 33 and 39 with zero positional error. Always choosing a particular body by ID or insertion order would disagree on other ticks.
- The probe over 481437 hits 481431 in Bullet and 481434 in Jolt. The isolated Bullet fractions both print as 0.24231869. Jolt measures 0.24231866 and 0.24231860. At exterior probe origins 113846 and 113980 a parallel initial overlap wins in Jolt. The nearby 113833 probe demonstrates a parallel initial hit that Bullet does accept. Each pair is tested together and with each body individually filtered.

**Prediction boundary**

The original server prediction test body is shared in physicsparity/prediction.hpp. Production code is unchanged. The optional setup installs separate Jolt movement callbacks in the predicted and authoritative WorldSession graphs before loading the rules. Independent counters verify both providers receive cylinder sweeps. A flat floor, one jump, duplicate movement delivery, 60 Hz inputs and 20 Hz snapshots were exercised for 120 ticks at 15, 30, 60, 144 and 240 FPS with zero or three delayed snapshots. All ten runs had zero corrections and ended within the existing 0.01-unit check against the Bullet control. This does not exercise a Jolt graphical client, a live network transport, moving world objects, or a multiplayer cutover.

The unresolved choice is how to handle exactly grazing motion and effectively simultaneous surfaces. Matching the original per-query numerical artifacts would require a compatible narrow-phase calculation and traversal order. A new deterministic contact and support policy would change some existing outcomes and needs a gameplay decision and separate review. Keep all failing diagnostics intact. Neither terrain behavior has changed.

With NUMIDIUM_BUILD_JOLT_TESTS restored to OFF, the client, native replay, server and server test targets built successfully. CTest passed 12/12. Rebuilding openmw-physics-reference and checking the original digests passed in ai-tests/physics-baseline-_n070lts. The separate strict run in ai-tests/physics-baseline-5ichir_r returned 1 for the same upstream stairs, seam and storm differences. Both original terrain diagnostics returned 1 with identical output to the saved controls and zero new server regressions. The isolated phase7a-client run through scripts/test_inventory_ui.py reported SINGLEPLAYER_PASSED and RESUMED_WORLD.

## Phase 7b — opt-in desktop and dedicated runtime

Starting point d7bdd5577c on migrate-to-jolt. See [the contact decision brief](physics-contact-decision.md) for measured examples. No gameplay contact decision has been applied.

NUMIDIUM_BUILD_JOLT_RUNTIME adds separate executables alongside the normal targets. Only those entry points register a per-world Jolt provider before loading. The shared physical world cast uses registered static solids for client prediction and authoritative WorldSession queries. Native queries exclude the registered solids, and the nearer hit wins. A mixed exact tie uses the existing whole Bullet cast. The original complete world remains available for visual interaction, animated collision, doors, legacy client physics and navigation. Both original terrain paths stay on Bullet. A moved, rescaled or disabled object is withdrawn from Jolt and stays native. Unsupported geometry and excess bodies beyond 16,384 per world stay native. No native handle is persisted or sent over the network. These are experimental mixed runtimes with additional memory cost.

Run from the repository root in PowerShell. The installed routes use isolated profiles under ai-tests.

```powershell
$data = 'C:\Steam\steamapps\common\Morrowind\Data Files'
$tests = 'apps/numidium_server/physicsparity'
cmake --preset msvc2026-x64 -DNUMIDIUM_BUILD_JOLT_RUNTIME=ON -DNUMIDIUM_BUILD_JOLT_TESTS=ON
cmake --build --preset relwithdebinfo --target numidium-jolt-server numidium-jolt-client numidium-physics-jolt numidium numidium-server numidium-server-test numidium-physics-native --parallel 2
ctest --preset relwithdebinfo --output-on-failure
python -B "$tests/runtime_smoke.py" --data $data
python -B "$tests/differential.py" --data $data
Push-Location ai-tests/physics-tests
$exe = '../../build/msvc2026-x64/RelWithDebInfo/numidium-physics-jolt.exe'
& $exe --runtime
& $exe --prediction
& $exe --probes
& $exe --probes ../physics-jolt-3lt7tizu/census.cfg
& $exe --probes ../physics-jolt-3lt7tizu/seyda.cfg
& $exe --probes ../jolt-runtime-vg37ic04/server.cfg
Pop-Location
```

Use the artifact paths printed by the scripts for fresh runs. The server.cfg for the rug is generated by runtime_smoke.py with --only loopback or the combined run. Run --only private for New Game and resume alone.

- CTest passed 13/13 including --runtime. The mixed scene test checks closest placement, filters, handles, movement, removal and re-enabling with native terrain and a door. The Jolt lifecycle check rejects stale references after body slot reuse. The ten synthetic prediction comparisons still had zero corrections. There was no live packet delay or correction count measurement.
- The installed New Game and resume tests passed through numidium-jolt-client.exe with the existing singleplayer script. Each recorded Jolt cylinder hits from the embedded authoritative server (908 and 115 static bodies). The dedicated test joined 127.0.0.1 in Balmora, Guild of Mages using the existing network, animation and input fixtures. NETWORK_PASSED appeared and both the client (116 static bodies) and dedicated server (114) logged Jolt cylinder hits. The run exited 1 on the unchanged animation check. The missing runback reproduces on rug 56841. See ai-tests/jolt-runtime-vg37ic04, including dedicated.log and network.log.
- A temporary comparison of identical queries on each complete Bullet world found four distinct divergent player sweeps at the rug. Temporary tracing was removed. The dedicated Bullet control in jolt-runtime-e97npynb and mixed runs in jolt-cross-_55_evv_ and jolt-cross-rgxl_hgr passed network and animation. All dedicated configurations also printed existing MWScript errors for the guild. A mixed pass does not establish agreement.
- differential.py exited 1 in physics-jolt-3lt7tizu with stairs, seam and three target differences. All four --probes invocations still exit 1. Logs are in ai-tests/physics-tests/final-*. The solver timing median/p95/p99 was 3400/18300/63900 ns for Bullet and 1000/5500/13300 ns for Jolt across 6,360 samples each. Concurrent test activity and the scope of the synthetic trace preclude a runtime performance conclusion.

### Default checks

```powershell
cmake --preset msvc2026-x64 -UNUMIDIUM_BUILD_JOLT_RUNTIME -UNUMIDIUM_BUILD_JOLT_TESTS
cmake --build --preset relwithdebinfo --target numidium numidium-server numidium-server-test numidium-physics-native --parallel 2
python -B "$tests/runtime_smoke.py" --data $data --bullet
ctest --preset relwithdebinfo --output-on-failure
python -B "$tests/baseline.py" --data $data
python -B "$tests/baseline.py" --data $data --strict
Push-Location ai-tests/physics-tests
& ../../build/msvc2026-x64/RelWithDebInfo/numidium-server-test.exe --physics-terrain
& ../../build/msvc2026-x64/RelWithDebInfo/numidium-server-test.exe --physics-terrain ../physics-baseline-o1ofiswx/seyda.cfg
Pop-Location
```

Both Jolt switches were restored to OFF and the normal client and server targets rebuilt. All 12 CTests passed. The Bullet control passed New Game, resume, dedicated join and the backward-run animation in ai-tests/jolt-runtime-vltbhbf_. The frozen baseline passed in physics-baseline-048rmh6d. The strict check exited 1 in physics-baseline-zpk20gi_ with the original upstream stairs, seam and storm differences. Both terrain comparisons exited 1 and matched their original reports, with 4/4 and 2,420/4,096 ray differences and zero server regressions.

### Linux

WSL Ubuntu 24.04 with GCC 13.3 produced three ELF x86-64 objects and syntax-checked the mixed header. Development headers were extracted locally using apt-get download and dpkg-deb -x into ai-tests/jolt-linux-check/sdk, without a global install. These commands use that directory and the existing pinned Jolt source.

```sh
cd ai-tests/jolt-linux-check
export TMPDIR=$PWD/tmp
g++ -std=c++20 -c -I../.. -I./sdk/usr/include -I../../build/msvc2026-x64/_deps/numidium_jolt-src -DJPH_DOUBLE_PRECISION -DNDEBUG ../../components/physics/backend/jolt/*.cpp
g++ -std=c++20 -fsyntax-only -x c++ -DBT_USE_DOUBLE_PRECISION -I../.. -I./sdk/usr/include -I./sdk/usr/include/bullet ../../components/physics/backend/bullet/partition.hpp
```

No full Linux application link or launch. WSL lacks CMake and the configured development dependencies, the Docker Desktop Linux engine was unavailable, and the repository workflow needs a push or PR. No CI publication or remote operation was attempted.

Resume with the Guild probe and the live loopback animation gate after a contact decision. Preserve both terrain baselines and all strict comparisons. Bullet remains the default.

## Phase 7c — departing support and one Jolt world-query provider

The later decision rules out Bullet runtime fallback. It supersedes the former partition, exact-tie retry and any suggested fallback in earlier sections. Starting from a0f41a125a, commit 00bf633462 fixes only departure from initial walkable support. See [contact decisions and remaining failures](physics-contact-decision.md).

### Scope and evidence

- The Jolt collector checks each candidate before updating its closest hit. It uses the existing cast collision tolerance and the caller's walkable slope, with no widening of the acceptance thresholds. Overlaps retain their own path. The custom character solver is unchanged.
- The experimental executables now use a single Jolt provider per physical query world. Unrecognized geometry and capacity failures propagate instead of silently switching engines. Server ray, sphere, capsule, cylinder and box casts, support, contacts, bounds, live transforms, disable/enable, proposed door poses, reach, line of sight and lazy visual detail queries use Jolt. The original cache test caught premature source release. Retaining the neutral mesh with each candidate restored the weak cache contract.
- Client prediction now sends all castWorld queries to Jolt, including registered doors, changing transforms, animated NIF children and streamed terrain. Client terrain keeps the SDK's distinct ray and hull diagonals. The server keeps its original geometry. Both the old and new strict terrain reports exit 1. Neither original disagreement was waived.
- The private ship test passed New Game, save and resume. The dedicated loopback route passed with Jolt cylinder hits in both processes (client 119 bodies, server 117). The old failure now produces walkforward, runback, NETWORK_PASSED and ANIMATION_PASSED. The final profile is ai-tests/jolt-runtime-qzspgu0e. Earlier successful runs include jolt-runtime-lbh2zkqq, jolt-runtime-jlzffto8 and jolt-runtime-lo11nzzr. Existing guild script diagnostics also appeared in the Bullet control.
- The Guild probe passed the four original departures, approach and downward contact, far-edge preservation, wall in both orders, jump, ceiling, landing, overlap and 70-tick walks off and onto the rug. The final Y/Z agree at -438.409882/-256.709869 and -280/-248.709869 respectively. The ten synthetic prediction runs had zero corrections. The real session did not measure correction frequency, WAN delay or multiple simultaneous clients.
- CTest passed 14/14 on the opt-in build. The unmodified synthetic server physics suite now runs through Jolt as an extra test. Installed server checks at both locations passed the jump and landing assertions, then exited 1 on the existing headwind check. All 12 interaction targets and all 313 placement rays matched in the original comparison. The movement comparison remains at 22/24, including passing steep slopes, blocked doorway and corner. Stairs at tick 24, seam identity and three radius-8 targets remain failures in ai-tests/physics-jolt-novsmj5v. The horizontal stair obstruction and sphere cases are outside the approved departure rule.
- With --terrain the Jolt ray and radius-8 cast hit/distance checks had zero new differences from their own respective controls at all four synthetic centers and 4,096 installed centers. The original controls still disagree on four synthetic and 2,420 installed rays. These measurements do not certify all normals or off-center contacts.

### Reproduction

Use the Phase 7b opt-in configure and build commands, then run the following from the checkout root. Replace scratch paths with the new artifact directories printed by the two Python runs. The Jolt terrain and installed physics checks, the original movement probes, the two radius-8 cell probes and differential.py intentionally still report the failures above.

```powershell
$data = 'C:\Steam\steamapps\common\Morrowind\Data Files'
$tests = 'apps/numidium_server/physicsparity'
ctest --preset relwithdebinfo --output-on-failure
python -B "$tests/runtime_smoke.py" --data $data
python -B "$tests/differential.py" --data $data
Push-Location ai-tests/physics-tests
$exe = '../../build/msvc2026-x64/RelWithDebInfo/numidium-physics-jolt.exe'
& $exe --runtime
& $exe --prediction
& $exe --physics
& $exe --probes
& $exe --probes ../jolt-runtime-qzspgu0e/server.cfg
& $exe --terrain
& $exe --terrain ../physics-jolt-novsmj5v/seyda.cfg
foreach ($cell in 'census','seyda') {
    & $exe --probes "../physics-jolt-novsmj5v/$cell.cfg"
    & $exe --physics "../physics-jolt-novsmj5v/$cell.cfg"
}
Pop-Location
cmake --build ai-tests/openmw-build --config RelWithDebInfo --target openmw-physics-reference --parallel 2
```

Then use the Phase 7b default checks, including restoring both switches to OFF. Logs are under ai-tests/physics-tests/jf-* and jfinal-ctest.log. The default CTest suite passed 12/12. The frozen baseline passed in physics-baseline-72r9hi0_. The strict upstream run in physics-baseline-66pziyjo exited 1 with the existing stairs, seam and storm differences. The default terrain logs matched the original saved reports exactly after sorting and have zero server regressions. The Bullet control passed New Game, resume and the dedicated animation run in jolt-runtime-ub8h9om_. Both Jolt options are OFF in the shared preset cache.

### What still prevents a Bullet-free build

These are development binaries. The shared scene still constructs the legacy world for existing consumers, including navigation. Static local bounds, actor casts, legacy graphical actor collision, camera/projectile paths, filtered client queries, native shape resources and tooling still have Bullet dependencies. No fallback is used to answer a failed Jolt movement query. The server's visual refinement uses Jolt and graphical visual picking still uses the renderer. The Linux object compile from Phase 7b passed again for the three Jolt files. Omit the obsolete partition header check. No standalone application build, link or run with Bullet absent has passed.

Resume with the unresolved stair and seam probes and radius-8 initial contacts. No change to the remaining gameplay policy, no Jolt default, no Bullet removal and no Oblivion expansion while these gates are open.

## Phase 7d — dedicated server isolation

See [the server dependency audit, commands and test results](physics-server-isolation.md) and [the contact sensitivity results](physics-contact-decision.md). Both Jolt server executables now link zero Bullet objects. The isolated server configuration also excludes the SDK at configure and compile time. Private New Game and resume, both loopback sessions, the frozen control and the focused Linux executable passed. Desktop physics still links Bullet, and strict parity remains blocked. Keep the default unchanged.

Resume with local placement identities and actor coverage for filtered graphical queries. Keep client terrain separate from server terrain and preserve both comparison suites. Do not substitute unfiltered casts or introduce a fallback.

## Phase 7e - graphical placement identities and actor filtering

See [the client query audit, fixtures, commands and remaining work](physics-client-queries.md). The graphical provider now resolves placement owners, applies both collision masks, and handles filtered rays, spheres, contacts, bounds and line of sight. The isolated server tests also exercise the graphical query adapter. Strict movement, targeting, upstream and terrain comparisons still fail in the recorded cases. The desktop still links Bullet. Neither the default nor the solver changed.

## Phase 7f - graphical worker dispatch and passive seam traces

See [worker queries, standing observations, linkage and reproduction](physics-worker-queries.md). The opt-in adapter now handles oriented actor sweeps, overlap recovery, water, standing placement resolution and projectile contacts. Both Jolt solvers still choose a different floor from the pinned controls on six moving seam ticks. A separate v2 proximity check reports both floors on nine stationary samples. Both checks remain strict. The desktop still links Bullet and the control remains the default.

## Phase 7g - isolated Jolt game and dedicated server

The [isolated desktop checkpoint](physics-isolated-desktop.md) covers batches 1–6, the clean Windows link and input audit, real gameplay runs, focused Linux tests and the remaining parity gate. Use NUMIDIUM_JOLT_ONLY_DESKTOP in a separate build for both standard entry points. The original comparison build remains available separately. The moving seam, stair cadence and three radius-eight disagreements still block cutover. Retain strict checks, both terrain policies and the existing v2 script baseline.
