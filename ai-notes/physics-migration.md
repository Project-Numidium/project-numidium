# Physics migration checkpoints

Work is local to `migrate-to-jolt` in `OpenMW-Nox`. Use [the parity notes](physics-parity.md) for the separate, pinned OpenMW worktree, original Numidium recordings, game data, and exact acceptance criteria.

| Checkpoint | Scope | Evidence under ai-tests |
| --- | --- | --- |
| 94aa1c4ef8 | Fixed OpenMW and Numidium/Bullet traces | physics-baseline-9b3cfnmh and physics-baseline-erz5f8yf |
| 04204c9b19 | Common data and transient scene handles | physics-baseline-r2yvkbl5 |
| c23d5fbacb | Filtered casts, contacts, support and bounds | physics-baseline-qzp9vx20 |
| Phase 3 | Indexed NIF geometry, immutable resource cache, shared scene and terrain data | physics-baseline-z8e4z6sb |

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
