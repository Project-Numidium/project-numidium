# Physics migration | Phase 0 checkpoint

**The two baselines are repeatable. Upstream cutover remains blocked.** The stock-reference comparison and the installed-content headwind assertion fail. Keep Bullet, the custom character solver, the tests and the 0.1-unit limit in place. No production behavior changed.

## What was compared

- OpenMW 0.53.0 at `1643e55d60cb2c1faf335477811f0fb155d33a60` is detached in `ai-tests/openmw-1643e55d60`. The [fixture patch](../apps/numidium_server/physicsparity/openmw.patch) adds a CMake target and two frame constructors. The upstream movement solver, stepper, actor trace and collision callbacks are unmodified.
- Numidium at `55ff6542b1c7a1f825bdd14b7372878bbde7ea51` on `migrate-to-jolt` uses its existing Bullet cast, SweepWorld and custom solver. The common [driver](../apps/numidium_server/physicsparity/replay.cpp) feeds both binaries local desired velocities at 60 Hz with a 16 by 120 cylinder (radius by full height) and Z-up feet coordinates. This isolates solver motion from game rules. The server test separately exercises Luau, prediction and 20 Hz replication.
- Each trace has 23 two-second cases and a 60-second walk, totaling 6,360 ticks. Ticks start at zero. The probe is a separate 64-unit downward sweep before integration. Its support ID, normal and fraction describe that probe. Velocity is displacement divided by the timestep. The standing body column records the post-step result. At the baseline revision SweepWorld discarded this identity. Phase 4 now propagates valid scene handles. The original raw Bullet fixture has no handle table, so -1 still marks unavailable data there. See [the migration notes](physics-migration.md) for scene coverage and the separate failing terrain check.
- [compare.py](../apps/numidium_server/physicsparity/compare.py) requires the complete scenario set, tick sequence and schema. It checks exact inputs, ground and slope flags, support hits and IDs, known standing IDs, position within 0.1 units, exact sustained positions and apex/landing timing within one tick. Repeat mode requires all fields except elapsed time to match exactly. Injected in-memory changes to position, grounding, slope, support ID, sustained displacement and inertia were detected.

## Measured results

Both implementations repeated exactly for all 6,360 samples excluding timing. **22 of 24** cross-reference scenarios passed the implemented checks. The standing jump peaked at tick 25 at Z 61.3777466 and landed at tick 52 on both. The 3,600-tick walk ended at Y 5400.00049 on both. No cross-reference drift was observed on this path.

| Failing gate | First observation | Isolation |
|---|---|---|
| Stairs | Tick 23, Y 40. OpenMW Z 0 and Numidium Z 1. The one-unit difference lasted one tick. | The hull reaches the first riser at Y 56. The discrepancy disappears when the diagnostic OpenMW cylinder uses Bullet's default margin. |
| Two adjacent floor boxes | Ticks 31, 32, 33, 35, 37, 40 and 41. At tick 31 the probes hit bodies 1 and 2 at the same fraction 0.015625. Positions agree. | Equal-height surfaces under the same hull yield different IDs. The same margin-only diagnostic removes the disagreement. |
| Installed-content headwind | At Speed 40, walk and headwind both move 2.33594 units per tick in Seyda Neen and 2.33333 in the Census Office. | The weather script publishes a boolean Storm. The C++ [movement bridge](../components/luav2/movement.cpp) only forwards doubles in pushAttributes. The [Luau branch](../files/data/scripts/numidium-v2/morrowind/locomotion.lua) cannot see that flag. The installed GMST and upstream code use fStromWalkMult (0.25), while the script reads fstormwalkmult with a 0.25 fallback. |

OpenMW and Numidium's native Actor set the hull margin to 0.001. The [server cast](../components/physics/cast.hpp) constructs a cylinder with Bullet's default margin. A **diagnostic-only** OpenMW run with that default passed 24/24 implemented checks. This run is excluded from the acceptance baseline. The solver's separate 0.2 movement clearance was untouched.

The initial 10 configured CTests passed in 10.61 s, including server physics in 1.89 s. All 11 procedural prediction combinations reported zero changes to predicted position during reconciliation over 120 ticks each. The installed runs at 30 FPS with no delay and 144 FPS with three snapshots of delay also reported zero corrections. The installed tests passed jumping, landing, overload, walking, running, sneaking, modified Speed, levitation and swimming before failing the new storm assertion. The Seyda Neen runs logged an existing unhandled MWScript dontsaveobject operation in signrotate.

The existing graphical binary passed SINGLEPLAYER_PASSED and RESUMED_WORLD through the repository's singleplayer fixture. This covers New Game and loading the private world. This initial run preceded the native test target. The rebuilt graphical client subsequently passed the same checks under ai-tests/physics-tests/phase0-native-client.

### Solver timings

VS 2026 x64 RelWithDebInfo, MSVC 19.52, double-precision Bullet, two consecutive baseline pairs. Times in microseconds for the instrumented call only.

| Run | Median | p95 | p99 |
|---|---:|---:|---:|
| Numidium 1 | 3.5 | 19.8 | 65.3 |
| Numidium 2 | 3.4 | 19.7 | 64.6 |
| OpenMW 1 | 117.2 | 263.7 | 590.6 |
| OpenMW 2 | 117.7 | 264.4 | 516.6 |

The stock tracer has a registered actor and short-trace logic. The server uses separate casts and no registered self hull. Different query paths and the large fraction of flat walking limit performance comparisons. These measurements exclude the probe, scene preparation, game rules, networking and rendering.

## Reproduction on this checkout

Run in PowerShell at the repository root. The existing detached tree already has the fixture patch applied. Only on a fresh checkout, create the detached tree and apply the patch once.

```powershell
git worktree add --detach ai-tests/openmw-1643e55d60 1643e55d60cb2c1faf335477811f0fb155d33a60
git -C ai-tests/openmw-1643e55d60 apply --ignore-space-change ../../apps/numidium_server/physicsparity/openmw.patch
```

The local SDK provides MyGUI 3.4.3 and LuaJIT as lua51.lib. The following assumes the project SDK and dependency source mirrors in deps.

```powershell
cmake -S ai-tests/openmw-1643e55d60 -B ai-tests/openmw-build -G "Visual Studio 18 2026" -A x64 "-DCMAKE_TOOLCHAIN_FILE=$PWD/deps/vcpkg-x64-windows-2022-2026-11-05/scripts/buildsystems/vcpkg.cmake" -DVCPKG_TARGET_TRIPLET=x64-windows -DVCPKG_APPLOCAL_DEPS=OFF -DBUILD_OPENCS=OFF -DBUILD_WIZARD=OFF -DBUILD_LAUNCHER=OFF -DOPENMW_USE_SYSTEM_MYGUI=ON -DMYGUI_STATIC=OFF -DOPENMW_USE_SYSTEM_YAML_CPP=OFF -DOPENMW_USE_SYSTEM_SQLITE3=OFF -DOPENMW_LOCAL_INSTALL=ON -DOPENMW_LTO_BUILD=OFF -DFETCHCONTENT_FULLY_DISCONNECTED=ON "-DFETCHCONTENT_SOURCE_DIR_GLM=$PWD/deps/sources/extern/glm" "-DFETCHCONTENT_SOURCE_DIR_RECASTNAVIGATION=$PWD/deps/sources/extern/recastnavigation" "-DFETCHCONTENT_SOURCE_DIR_MYGUI=$PWD/deps/sources/extern/mygui" "-DFETCHCONTENT_SOURCE_DIR_SQLITE3=$PWD/deps/sources/extern/sqlite3" "-DFETCHCONTENT_SOURCE_DIR_YAML-CPP=$PWD/deps/sources/extern/yaml-cpp" "-DFETCHCONTENT_SOURCE_DIR_UTFCPP=$PWD/deps/sources/utfcpp" "-DFETCHCONTENT_SOURCE_DIR_PUGIXML=$PWD/deps/sources/pugixml" "-DLuaJit_LIBRARY=$PWD/deps/vcpkg-x64-windows-2022-2026-11-05/installed/x64-windows/lib/lua51.lib" "-DNUMIDIUM_PARITY_DRIVER=$PWD/apps/numidium_server/physicsparity/replay.cpp"
cmake --build ai-tests/openmw-build --config RelWithDebInfo --target openmw-physics-reference --parallel 2
cmake --preset msvc2026-x64
cmake --build --preset relwithdebinfo --target numidium-physics-native numidium-server-test numidium
ctest --preset relwithdebinfo --output-on-failure
ctest --preset relwithdebinfo -R "^numidium-server-physics$" -V
```

Saved traces are under `ai-tests/physics-tests`. Inspect these without rerunning the binaries. The final comparison is expected to exit 1 until the recorded disagreements are addressed.

```powershell
Push-Location ai-tests/physics-tests
$compare = '../../apps/numidium_server/physicsparity/compare.py'
python $compare --repeat numidium-final-1.csv numidium-final-2.csv
python $compare --repeat reference-final-1.csv reference-final-2.csv
python $compare diagnostic-margin.csv numidium-final-1.csv
python $compare reference-final-1.csv numidium-final-1.csv
Pop-Location
```

For new measurements use a fresh run directory. The existing configs under ai-tests are local assets. For the base exterior, set data to the installed Morrowind Data Files directory, content to Morrowind.esm, fallback-archive to Morrowind.bsa, and cell to Esm3ExteriorCell:-2:-9. The Census Office uses cell=Seyda Neen, Census and Excise Office.

```powershell
$run = New-Item -ItemType Directory -Path ("ai-tests/parity-" + [guid]::NewGuid())
Push-Location $run.FullName
try {
    $originalPath = $env:PATH
    $sdk = (Resolve-Path "../../deps/vcpkg-x64-windows-2022-2026-11-05/installed/x64-windows/bin").Path
    $env:PATH = "$sdk;$sdk/Release;" + $env:PATH
    $reference = '../openmw-build/RelWithDebInfo/openmw-physics-reference.exe'
    $server = '../../build/msvc2026-x64/RelWithDebInfo/numidium-server-test.exe'
    $compare = '../../apps/numidium_server/physicsparity/compare.py'
    foreach ($i in 1,2) {
        & $server --physics-parity | Set-Content -Encoding ascii "numidium-$i.csv"
        if ($LASTEXITCODE) { throw "Numidium replay failed" }
        & $reference | Set-Content -Encoding ascii "reference-$i.csv"
        if ($LASTEXITCODE) { throw "OpenMW replay failed" }
    }
    python $compare --repeat numidium-1.csv numidium-2.csv
    python $compare --repeat reference-1.csv reference-2.csv
    python $compare reference-1.csv numidium-1.csv
    & $server --physics ../cell-labels/dialogue.cfg
    & $server --physics ../cell-labels/expansions.cfg
    & $server --physics ../cell-labels/travel.cfg
    & $server --physics ../physics-tests/phase0-census.cfg
} finally {
    $env:PATH = $originalPath
    Pop-Location
}
```

For the isolated graphical check run the following from a fresh subdirectory of ai-tests. The fixture creates a private profile and launches numidium.exe twice.

```powershell
@'
from pathlib import Path
import sys
sys.path.insert(0, str(Path('../../scripts').resolve()))
from test_inventory_ui import run_game
profile = Path("phase0-client").resolve()
profile.mkdir(exist_ok=False)
run_game(Path("../../build/msvc2026-x64/RelWithDebInfo/numidium.exe").resolve(),
         Path("C:/Steam/steamapps/common/Morrowind/Data Files"), profile, "singleplayer")
'@ | python -B -
```

## Three distinct checks

1. Both frozen references repeat exactly in the measured configurations. The MSVC x64 fingerprints cover every CSV field except the solver clock, including the original two stored pairs. The script has no mode to rewrite fingerprints.
2. The behavior-preservation check rejects any new measurement, missing row, changed query or unexpected installed-data result. A changed result requires investigation even if it appears to be an improvement.
3. The upstream gate stays closed. The original comparator rejects the stairs and seam results. The installed-content test exits 1 when the headwind does not slow movement. These failures are visible in both modes. The strict mode also returns failure to the caller. Revisit the exact known differences only as part of a separate behavior change.

From the repository root after the builds below, run

```powershell
python -B apps/numidium_server/physicsparity/baseline.py --data "C:\Steam\steamapps\common\Morrowind\Data Files"
python -B apps/numidium_server/physicsparity/baseline.py --data "C:\Steam\steamapps\common\Morrowind\Data Files" --strict
```

The first command exited 0 with all configured traces repeatable and no additional regression. The second returned 1. Each run writes fresh evidence under ai-tests/physics-baseline-*. The initial runs were 9b3cfnmh and erz5f8yf. Both runs checked the base master at Seyda Neen and the Census Office twice.

The native Numidium test links numidium-lib and runs the client ActorWorld with fixture frame constructors defined only by the test. All 6,360 non-timing samples match the upstream reference, including the supporting object. Both native binaries also agree on 360 extra ticks for water-plane support, startup penetration recovery and another actor in the path. All three executables agree on 12 geometric probes for target selection, door transforms, openings, sight, sphere sweeps for camera and projectile paths, object placement, range and zero-length casts. These are geometric probes. Gameplay pickup, placement, portal travel, obstruction of a moving door, exterior handoff, streaming, persistence, navigation and prediction are exercised by the server CTests. New Game and private-world resume are exercised by the isolated graphical fixture. All 12 configured CTests passed in 12.84 s.

The user-approved migration keeps the behavior-preserving abstraction independent of the eventual cutover. API work may continue on Bullet with the repeatability and regression checks. Water walking and unsticking were tested on the native path. Full game-level cross-engine traces for every interaction, Linux, Jolt and end-to-end rendering and network performance are still outside this baseline. Do not use these results to justify a backend switch.

## Follow-up behavior investigation

Preserve both reference pairs. Investigate matching the native hull margin in a separate change. Measure clearance, equal-distance support identity and latency replay before selecting a policy. Verify boolean forwarding and the stock storm setting for both prediction and authority without folding any game-rule change into the API refactor.
