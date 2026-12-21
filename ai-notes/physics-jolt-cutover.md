# Jolt cutover | batches 7–9

Branch `migrate-to-jolt`, cutover `4ec43837a7` and contact follow-up `88b4d6214f`. The last separate development controls were available at `a1defa440f`. Commit `7f50a70b68` records the passive floor and combat tests before cutover. Garet authorized deferring small discrepancies after investigating gameplay, including the stair timing difference. The comparison programs still report those discrepancies and return nonzero.

## Runtime and build

The standard game, dedicated server, navigation generator and collision inspection tool use Jolt. There is no physics selection option, runtime retry against another library, or legacy geometry provider. The shared character solver still owns stepping, sliding and grounding. Recast consumes shared collision geometry. The graphical client and server keep their respective terrain triangulation and contact behavior. The old tool is now `numidium-collisionobjecttool`. The Jolt build recipe is in `extern/jolt.cmake`.

Use the standard Visual Studio 2026 x64 presets from the repository root.

```powershell
cmake --preset msvc2026-x64
cmake --build --preset relwithdebinfo --parallel 3 -- /p:CL_MPCount=6 /p:UseMultiToolTask=true /p:EnforceProcessCountAcrossBuilds=true /p:LinkIncremental=false
ctest --preset relwithdebinfo --output-on-failure
$p = 'apps/numidium_server/physicsparity'
$data = 'C:/Steam/steamapps/common/Morrowind/Data Files'
python -B "$p/runtime_smoke.py" --data $data
python -B "$p/baseline.py" --data $data --strict
python -B "$p/differential.py" --data $data
python -B "$p/standing.py"
```

For a fresh isolated Windows input audit use a new build directory. Run from a VS developer shell with dumpbin available. The extra project include only requests linker maps. Do not reuse a legacy build for this check.

```powershell
$dir = 'ai-tests/jolt-audit'
New-Item -ItemType Directory -Force $dir
@'
function(write_physics_maps)
    foreach(app IN ITEMS numidium numidium-server)
        target_link_options(${app} PRIVATE "/MAP:${CMAKE_BINARY_DIR}/${app}.map")
    endforeach()
endfunction()
cmake_language(DEFER CALL write_physics_maps)
'@ | Set-Content "$dir/maps.cmake"
cmake --preset msvc2026-x64 -B $dir -DCMAKE_PROJECT_Numidium_INCLUDE="$PWD/$dir/maps.cmake" -DCMAKE_DISABLE_FIND_PACKAGE_Bullet=TRUE -DBUILD_OPENCS=OFF -DBUILD_LAUNCHER=OFF -DBUILD_WIZARD=OFF -DBUILD_TESTING=ON
cmake --build $dir --config RelWithDebInfo --target numidium numidium-server numidium-navmeshtool numidium-collisionobjecttool numidium-physics-jolt numidium-physics-worker numidium-server-test --parallel 3 -- /p:CL_MPCount=6 /p:UseMultiToolTask=true /p:EnforceProcessCountAcrossBuilds=true /p:LinkIncremental=false
foreach ($app in 'numidium','numidium-server') {
    python -B "$p/audit_link.py" "$dir/RelWithDebInfo/$app.exe" "$dir/$app.map" --isolated --consumers
}
python -B "$p/runtime_smoke.py" --data $data --build "$dir/RelWithDebInfo"
```

The local isolated tree is `ai-tests/jolt-final` with maps under `ai-tests/physics-tests/only-*.map`. CMake reported the disable switch unused because discovery was removed. A scan of 211 generated Visual Studio projects found no Bullet include or library references. Both maps contain 106 Jolt objects and zero BulletCollision or LinearMath entries. Both audits read 31 compiler, 24 archive and seven linker logs with no Bullet inputs. The staged import searches covered 30 client images and 14 dedicated images with no Bullet dependency. The shared dependency bundle on this machine still contains the old SDK. A fresh host without that bundle was not tested.

## Gameplay checks

Run the following from the repository root after defining `$data` above. The cell probes use the installed Morrowind data and generated local config files only. A failing probe does not cancel subsequent probes in ordinary PowerShell.

```powershell
$bin = Resolve-Path build/msvc2026-x64/RelWithDebInfo
$work = New-Item -ItemType Directory -Force ai-tests/physics-gameplay
Push-Location $work
try {
    foreach ($pair in @{ship='Imperial Prison Ship';guild='Balmora, Guild of Mages';seyda='Esm3ExteriorCell:-2:-9';census='Seyda Neen, Census and Excise Office'}.GetEnumerator()) {
        @("data=`"$data`"",'content=Morrowind.esm','fallback-archive=Morrowind.bsa',"cell=$($pair.Value)") | Set-Content "$($pair.Key).cfg"
    }
    & "$bin/numidium-server-test.exe" --chargen $data
    & "$bin/numidium-server-test.exe" --gameplay-contacts
    & "$bin/numidium-server-test.exe" --gameplay-contacts seyda.cfg
    & "$bin/numidium-server-test.exe" --gameplay-contacts census.cfg
    & "$bin/numidium-physics-jolt.exe" --probes
    foreach ($cell in 'ship','guild','seyda','census') {
        & "$bin/numidium-physics-jolt.exe" --probes "$cell.cfg"
    }
    & "$bin/numidium-physics-jolt.exe" --terrain
    & "$bin/numidium-physics-jolt.exe" --terrain seyda.cfg
} finally { Pop-Location }
```

- In the controlled player crossing, two passive MWScript activators observe the same flags and pose over 36 gameplay ticks as the pre-cutover server. Both register on ticks 9–13. The exact native standing object still differs on six of 120 moving ticks (30, 34, 36, 38, 39 and 40) on both Jolt paths, with no pose differences. The separate existing v2 proximity test reports both objects in nine of 15 stationary samples. Scripts depending on exact support identity remain a compatibility risk.
- The authoritative combat test uses real attack processing, installed scenery and a controlled target 64 units ahead. Among 210 sampled swings, 126 start clear in both builds and 84 overlap in at least one. Eight overlap classifications differ. With two additional clear controls, there are zero changes in target reach across 137 exterior and 75 interior outcomes. This is bounded automated gameplay coverage. It cannot establish equivalence for every attack or mod.
- The ship escort exposed upward sweeps blocked by the initial deck contact. For shallow contacts at a cylinder foot, orient the normal toward the actor, account for the rounded rim on a slope, and compare the surface point with the analytical cylinder foot height using the unchanged collision tolerance. The cylinder-side point can be unreliable at a triangle edge, even along the normal. A repeated stall on the approach at (-9320.558594, -72840.851562, 151.262573) verified that requiring both reported points at foot height could block a valid departure. The installed probe covers both directions. Continue looking for actual obstructions. Three installed guard poses on the deck and ramp retain downward support and allow departure. At the returning dock guard position (-9859.441406, -72533.953125, 165.498520), the probe previously hit the floor at fraction zero going up. It now misses upward, still hits downward and detects the separate 0.1-unit overlap. The original Balmora rug, wall, ceiling, landing and overlap tests remain in place. The speed fixture now paces the initial AITravel window at the server's 20 Hz to permit asynchronous tile builds. The simulation tick numbers, measurement interval and thresholds are unchanged.

### Overlap versus movement

A disposable historical probe in `ai-tests/physics-tests/legacy-contact` used `cast.hpp` from `a1defa440f` with the earlier double-precision SDK and the installed (-2, -9) LAND heights, alternating triangle diagonals and original cell translation. No archive or code from that probe is part of either application. The cylinder radius was 16 and height 120. At the exact returning guard pose on the slope, Bullet reported overlap, a fraction-zero downward hit and no upward obstruction for 2 or 34 units. At 0.1 units higher there was no overlap and the two-unit downward fraction was 0.0499313. At 0.1 units deeper it still allowed upward departure despite overlap.

Jolt now allows upward departure from the touching pose, continues collecting other blockers and keeps the downward hit. The 0.1-unit embedded case intentionally still reports an initial hit in Jolt. Overlap recovery remains separate. The narrow rule in `components/physics/backend/jolt/scene.cpp` applies to upright cylinder queries, including other callers using that hull. It requires fraction zero, a walkable angle, a nonnegative dot product between the upward normal and the motion, and a surface height at the cylinder foot within the existing tolerance. The collector continues to any later obstruction. No asset names, placement IDs or global tolerance changes are involved. The solver, overlap tests and rigid bodies have separate responsibilities.

The shared solver already targets a one-unit ground offset. Near the floor it sweeps upward up to twice that offset and takes half the available travel. The graphical unstuck routine also tries a vertical correction if the combined contact correction fails. A broader escape tolerance would need to keep upward recovery, grounding and actual obstructions distinct in both client and server. No extra push was added.

Another conditional controls the reported height of a horizontal cylinder contact on an upright box. The shared side spans multiple possible contact heights. The adapter interpolates a stable point from both shapes' half heights when their vertical intervals overlap. It leaves the fraction, normal and target alone. That rule does not apply to sloped boxes or vertical movement.

### Seyda Neen uphill turn

The graphical pre-step in `apps/numidium/mwphysics/mtphysics.cpp` still runs `MovementSolver::unstuck` against Jolt contacts. It attempts a contact correction and then a vertical correction if needed. Predicted and authoritative v2 motion use `MovementService::simulate` and `SweepWorld` with the shared character solver. They do not call that graphical pre-step. In this case Jolt returned a zero-fraction hit against the walkable floor even for the upward step and clearance sweeps, leaving zero travel for the solver's existing one-unit ground offset.

Reproduced on the shared Windows build at `135834f8ad` using a private copy of a save. Starting at (-11558, -69837, 191), yaw zero, walk downhill for 17 enabled inputs, pause 13, then reverse for 120. The actor stopped at (-11558, -69835.09375, 189.51611328125) and could no longer jump or reverse. The same failure occurred with only LAND present. The bridge is unnecessary to reproduce it. At the saved turn the vertical difference between the surface point and analytical rounded foot was about 0.00017 world units.

`Locomotion.Character.UpwardEscape` in `files/data/scripts/numidium-v2/morrowind/locomotion.lua` sets the maximum foot error for an initial walkable contact on straight upward cylinder sweeps. Rebuild after changing it. Zero or omission uses native precision. The setting must be finite, nonnegative and at most the character collision margin (0.2). It does not translate an actor. The collector looks for the next obstruction. Other directions, actual overlap queries, terrain triangles and the shared stepping algorithm are unchanged.

With native precision, all eight compass directions and jumping produced zero displacement from the blocked pose over 60 ticks in the full 233-body scene and terrain alone. At 0.001 the original route cleared, but two of 72 headings (five-degree increments, speed 140, 60 Hz, one second) still stopped on bare terrain. At 0.004 none ended stationary for five consecutive ticks in either scene. The second contact also blocked at 0.002. The installed `--probes seyda.cfg` checks `uphill-turn` and `uphill-turn-terrain` separately from the existing radius-8 failures. The latter slope check includes the second contact. CTest `numidium-jolt-runtime` checks opt-in behavior, downward support, overlap, deeper penetration and a ceiling five units overhead.

On the rebuilt Windows client a replay of the downhill and uphill inputs reached Y -70104 before the jump. Z rose from 222 to over 273, returned to 222 and the actor could move both ways again. The source snapshot was unchanged. No save is required for either permanent slope test. The Windows build and 20 CTests passed. The unchanged strict checks still report the stair and seam cases, three radius-8 target differences, standing identity, exterior spawn and headwind issues.

### Swimming and shared penetration recovery

OpenMW `1643e55d60` sets the feet threshold to the cell water level minus the actor's rendered height times `fSwimHeightScale`. Above it an unsupported actor falls and cannot gain altitude by looking up. Below it pitch steers swimming, gravity stops accumulating, and an upward step that would leave the water loses its vertical component. The same boundary drives movement and the displayed swimming state. The shared solver needs the level even on an entry tick that starts above the water.

Read the humanoid and beast skeleton bounds once during content loading. Streamed cells can be registered before their collision scenes exist. Preserve the loaded heights when restoring old snapshots and leave the two derived fields out of the SQLite simulation data. Apply race, sex and reference scaling independently of the collision hull. If a model height is unavailable, use the existing movement bounds. Controls and animation use simulated feet, including the predicted position in multiplayer.

The observed Morrowind player model height was 133 and the installed scale was 0.9. From feet Z -75 in water at zero, the third-person replay entered `idleswim` at -123.22, dove with `swimwalkforward`, and stayed in `idleswim` at -119.77 after rising. The old half-height rule stopped the ascent near -60 with an airborne pose. The uphill turn, jump and landing also passed on the archived slope snapshot. The source snapshots were unchanged.

`Physics::recoverCharacter` now owns the pre-step for graphical workers, NPCs and shared player simulation. Each adapter supplies solid contacts. Ignore separating contacts, bound the summed push by the largest individual axis displacements, then try vertical corrections if needed. Accept only a reduction in maximum penetration. Stop after ten attempts until the actor moves ten units. Keep the existing straight-up clearance rule separate. Horizontal Jolt sweeps need the actual penetration axis to distinguish a wall being left from a second wall ahead.

Network protocol 41 carries player recovery attempts and the last blocked position in full snapshots and corrections. Prediction restores them before replay. Upgrade client and server together. No save conversion is needed. `apps/numidium_server/testphysics.cpp` covers the rendered waterline, partial immersion, swimming at the surface, restored cells, NPC placement, separating and opposing walls, retry limits and replay. Run the Windows preset and strict comparisons above. The old stair, seam, radius-8, spawn, standing identity and headwind comparison failures remain visible.

## Strict results to retain

The frozen OpenMW `1643e55d60` and Numidium controls in `apps/numidium_server/physicsparity/references` replace the need to build a second backend. The historical replay and external OpenMW patch can be recovered at `a1defa440f`. The local source captures include `ai-tests/physics-baseline-xs1xbt7t` and `ai-tests/standing-ot_ay_57`. Motion hashes exclude timing. The comparison scripts independently verify current Jolt repeatability.

- 22/24 movement scenarios and all 12 interaction targets agree with the frozen server. The stair rises one tick earlier, with a transient difference of 16 units in height and about 1.87 units along the path. The other mismatch is seam support. Tiny stair tangent and support probes remain red.
- In 313 vertical casts per radius, no hit/miss changes occurred. Radius zero has no target changes. Radius eight has one different interior and two different exterior targets, with two distance differences. These are geometry probes, not a count of missed swings.
- Static terrain probes still report four small-fixture and 2,420 installed client/server disagreements. Each side matches its own saved responses. Do not collapse the two terrain policies while debugging these results.
- The installed storm still gives no headwind slowdown. The automatic exterior test spawn is (-12736, -70144, 26) versus (-12868, -70212, 26) in the frozen control. This alternate clear position also occurred before cutover in Jolt. It is separate from the scripted prison ship start. The installed jump/landing and prediction checks still report zero corrections.

## Verification notes

The normal Windows build includes the editor, launcher and tools. CTest passed 20/20. A focused build of the changed NIF and Recast/Detour test sources against the shared components passed 212 tests in ten suites. Reproduction on this checkout uses the local GoogleTest sources in the yaml-cpp tree and `python -B ai-tests/physics-tests/check_geometry.py` from a VS developer shell. That scratch harness is local. The permanent test sources live in the component test suite. Focused Ubuntu/WSL checks covered actor sweeps, handles, client placement, worker queries, contact, occupancy, line of sight and water. Full Linux application builds and hosted CI were not run. Stale MSVC debug records triggered LNK1103 in several tools during incremental linking. Rebuilding the affected projects regenerated them. The standard solution and both isolated tools linked, then both runtime dependency audits passed again. See `ai-tests/physics-tests/completed-*.log`, `dock-*.log` and `end-geometry.log`.

The desktop checks use the scripted game entry point and new disposable profiles with installed data. The end-to-end tests include a private New Game, pause and title return, resuming the saved world and connecting the real graphical client to a dedicated server over loopback for movement and animation. Both configurations passed after the final dock fix in `ai-tests/jolt-runtime-nfvs245b` (standard) and `ai-tests/jolt-runtime-zyynqaxy` (isolated). Earlier timing-sensitive failures include an extra loading screen during parallel builds and a Jiub head-look assertion on resume. Previous intermittent gesture and menu assertions also remain open. The UI checks were unchanged. There was no manual playthrough, WAN or multiplayer stress test.

The server introduction test traverses the ship, gangplank, dock and Census Office, then saves a character with each stride setting. After the two dock fixes, both settings completed on both builds and measured 173.187 and 138.549 units/second in `ai-tests/physics-tests/play-final/full-route0.log` and `full-route1.log`. Dialogue with Fargoth and travel from Balmora to Ald-ruhn also passed. Keep the strict test results separate from CTest and gameplay checks.
