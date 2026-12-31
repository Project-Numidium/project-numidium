# Oblivion Imperial Prison implementation plan

Baseline `4dae075356` on main, after [rendering phase 1](vsg-rendering-phase-1.md). This expands the first playable cell milestone in the [Oblivion inventory](oblivion-support.md). Jolt is the physics backend. Use the current OSG client for reference captures. VSG can consume the same placement and render data later.

**First playable milestone, end of phase 5.** From the existing Oblivion title, choose New, enter the correct cell facing the intended direction, walk and look around in first person, collide with the floor, walls and closed gate, pause, return to title and repeat. The embedded server owns the player. A dedicated server must be able to simulate the same cell without a window. Phase 5.5 adds contact with loose props and articulated scenery. Phase 6 adds activation, the secret passage and travel. Phase 7 adds saves and multiplayer. Phase 8 takes the party to the first ambush room.

## What the installed game establishes

Read-only inspection of `C:\Steam\steamapps\common\Oblivion\Data\Oblivion.esm` confirmed these records. IDs below are local to the stock master. Resolve them against the loaded plugins. Coordinates are source values rounded for inspection.

| Record | Evidence and use |
| --- | --- |
| `ImperialDungeon01` · CELL `0001FBB9` | 453 REFR, 9 ACHR, 5 ACRE and 1 PGRD. The REFR include 387 STAT, 19 LIGH, 11 DOOR and 9 ACTI. Six child records are initially disabled and seven have enable parents. These sets overlap. |
| `Charactergen` · QUST `0002466E` | Stage 5 moves the player to `CGPlayerStartMarker`. This resolves the earlier spawn question. The E3 marker is a different reference. |
| `CGPlayerStartMarker` · REFR `00032AB5` | XMarkerHeading at `(567.867, -53.917, -101.598)`, Z rotation `1.329` radians. Use the loaded transform, then validate feet placement and heading in the engine. `Player` NPC_ `00000007` is a base record, not the network actor ID. |
| `CGPlayerCellDoor` · `0001FC44` | Has lock and ownership data. Use it as the closed barrier and first denied interaction. |
| `CGPrisonWallSwitchRef` · `0004E90D` and `CGPrisonSecretWallRef` · `0001FC41` | Both are ACTI. The switch script references the wall's forward animation and quest stage 22 references its reverse. A generic hinged door alone cannot handle this passage. |
| Teleport doors | `0004F7A2` ↔ `0004F795` stays in the cell. `00026C11` ↔ `000225F4` goes to `ImperialDungeon02` (`00022288`). `000248B2` ↔ `00025041` goes to `ImperialDungeon04` (`00022FF6`). These are XTEL links, not evidence that travel is allowed at game start. |

## Integration status

| Boundary | Current behavior | Remaining work |
| --- | --- | --- |
| Application | [game.lua](../files/data/scripts/numidium-v2/game.lua) already selects [Oblivion startup](../files/data/scripts/numidium-v2/oblivion/startup.lua). [Engine](../apps/numidium/engine.cpp) keeps application services alive and pumps session updates and synchronization once per replica frame. | New is enabled for playable profiles. Continue uses the newest compatible private profile. Load lists private saves. Multiplayer supports hosting, hosting a copy and joining. |
| Content | [Session](../components/network/session.cpp) and the dedicated server share [Content::loadWorld](../components/network/content.cpp). Both use the TES4 index and resolve the player start before admission. | The floor and gate have been compared with the Jolt overlay. Keep the checks when extending animated collision. |
| Rules | [SessionScripts](../components/network/sessionscripts.cpp) uses the policy selected by the content catalog. The [Oblivion module](../files/data/scripts/numidium-v2/oblivion/session.lua) supplies the start, clock, movement, rigid body policy and activation defaults. | Compare movement with original-game measurements when available. The optional scenario module advances the shared escort. Combat begins in a later milestone. |
| Presentation | [SceneView](../apps/numidium/mwluav2/sceneview.cpp) attaches the assigned cell directly to the replica. [NetworkView](../apps/numidium/mwluav2/networkview.cpp) retains the native Morrowind player and equipment adapters. | The Oblivion controls, pause menu and HUD are in Luau. Validate the original heading in game. |

## Phase 1 — Load the cell headlessly

**Implemented for TES4 interiors.** The [index](../components/esmloader/tes4index.cpp) maps plugin-relative keys to the winning records. The [cell reader](../components/esmloader/tes4cell.cpp) loads children on demand and keeps excluded references with their reasons. The server and client share the record definitions and marker filtering. The loader has no default prison cell, player marker or quest policy. The [Oblivion startup module](../files/data/scripts/numidium-v2/oblivion/startup.lua) selects the starting cell when the session service becomes available.

The phase 1 visual approximation produced 335 collision entries from 389 model placements. Phase 3 supersedes this count with the authored collision result below.

The [interior test](../apps/components_tests/esmloader/testinteriors.cpp) runs with synthetic plugins in CTest. To include the stock data, run the following from a disposable directory under `ai-tests/` one level below it.

```powershell
& ../../build/msvc2026-x64/RelWithDebInfo/numidium-esmloader-test.exe 'C:\Steam\steamapps\common\Oblivion\Data\Oblivion.esm'
```

### Original acceptance criteria

- Start with an opt-in local data test. Reproduce the catalog skip and world rejection, then make the test resolve the cell, marker, gate, wall pair and all four outgoing XTEL records. Keep permanent synthetic tests independent of the licensed data.
- Reuse the [ESM4 reader](../components/esm4/reader.cpp) and [reference parser](../components/esm4/loadrefr.cpp). Index master mappings, winning overrides, persistent and temporary children, deleted references, enable parents, scale, transform, base model, lights, ambient cell data, locks and links. Report unsupported types separately. Retain actor and creature identities without starting AI.
- Populate [WorldContent and CellContent](../components/esmloader/worldcontent.hpp) for interiors. Resolve editor IDs at the boundary. Use plugin identity plus local FormID for durable keys and map those to existing runtime IDs. Test the client's extra `builtin.nscripts` offset, two plugins with the same local ID and a changed load order. Keep localized names for display.

**Pass when** server and client agree on a sorted placement inventory, including reasons for each exclusion. Markers never render or collide. Missing masters, unknown cells and broken links give actionable errors. A TES3 fixture still loads unchanged.

## Phase 2 — Run an authoritative Oblivion session

**Implemented and tested headlessly.** The [rules selector](../components/luav2/sessionrules.cpp) attaches trusted Luau policy to the validated record catalog. The script bundle carries it to the authority, replica and prediction. TES4 network and save fingerprints include the embedded policy source, so changing it requires a rebuild and matching content. The existing TES3 fingerprints and service modules remain in use for Morrowind.

[Oblivion session policy](../files/data/scripts/numidium-v2/oblivion/session.lua) selects the cell, player base and marker. C++ validates the base and transform, queries Jolt and supplies the first pose to the roster. A character keeps its UUID and saved pose when assigned a new runtime actor. The player base resolves independently of both. The shared tick advances simulation seconds. Activation defaults to rejection. The server skips TES3 calendar, weather, combat, dialogue, inventory defaults and MWScript.

The [interior test](../apps/components_tests/esmloader/testinteriors.cpp) admits private and dedicated clients over a synthetic solid floor, compares input with client prediction, checks private pause, restores a saved SQLite pose, and rejects mixed formats and missing markers. The optional stock check above also resolves the real player and spawns at the prison start. Phase 4 adds client presentation. The playable New transition remains in phase 5.

### Original acceptance criteria

- Select a game ruleset from the validated ordered content on both ends. Carry it through the script bundle, compatibility checks and world creation. Preserve existing Morrowind behavior. Reject unsupported combinations before admission.
- Keep the clock, fixed tick, graph, replication, Jolt queries and session lifecycle shared. Provide a minimal Oblivion Luau v2 simulation step, movement parameters and default-deny activation rules. Gate TES3 globals, calendar, weather, combat, inventory defaults, dialogue and MWScript initialization. The server must still install its simulation callback.
- In [WorldSession](../components/network/worldsession.cpp) and [PlayerRoster](../components/network/playerroster.cpp), separate character UUID, runtime actor and player base. Resolve the Oblivion start marker from game policy into `mEntry`. Carry its rotation through initial `mSpawn`, which currently copies only coordinates and cell. Restored characters keep their saved pose.

**Pass when** a synthetic interior with a solid floor admits a private player and a dedicated client, advances the same input, pauses only the private world and disconnects cleanly. No dummy TES3 player, settings or graphics context are needed.

## Phase 3 — Prove the prison is walkable in Jolt

**Implemented and tested headlessly.** The [NIF reader](../components/nif/havokcollision.cpp) follows authored collision links from scene nodes through rigid bodies to shapes. Jolt builds acceleration structures from the geometry under MOPP wrappers. Early bhk lengths use seven model units per Havok unit. Triangle strip vertices already use model units. Node transforms, transformed bodies, shape transforms, placement scale, winding and nonblocking filters apply during import and placement. No prison model needed visual fallback. Later NIF streams still log per-asset visual fallback. This covers static collision. The secret wall and gate remain closed.

The [Luau v2 session policy](../files/data/scripts/numidium-v2/oblivion/session.lua) owns the character dimensions, eye height, allowed spawn search, slope, step probes, gravity, fall speed, movement speeds and jump. The [shared movement service](../components/luav2/movement.cpp) checks support and standing clearance at the authored marker and again at the rounded network position. A positive `SpawnDrop` opts into the bounded search. Morrowind retains its existing search. The values are tuned for prison traversal and await comparison with original Oblivion.

The optional installed-data test above verified the following with the stock master and Meshes BSA.

- Dedicated and client-supplied VFS paths each produced 467 references, 389 placements, 336 collision bodies and four portals. Floor `0001FC04` uses triangle strips, gate `0001FC44` has two convex hulls, wall `0001FC41` has two boxes and trigger `00097A3B` stays nonblocking.
- The player settled near `(568, -54, -102)` with the marker heading. A 415-tick replay checked grounding, turns, stopping one radius from the locked gate, wall sliding and standing still. A separate 166-tick test started on stair `00032B45` and climbed about 135 units. The longer step probes let the shared solver clear a slanted riser.
- Private and multiplayer authority positions agreed within 0.001 units on every replay tick. A separate 90-tick gate approach compared the private and loopback network paths within 0.01 units at each sampled snapshot. Synthetic checks cover malformed geometry, filters, transforms and unsafe starts without requiring installed game files.

**Morrowind regression check.** A comparison with the affected sources rebuilt from `ae7b9712e7` gave identical body counts, spawns, movement distances and jump/landing results in the Seyda Neen exterior and Census Office. Both had zero prediction corrections at 30 and 144 FPS. The [historical baseline](../apps/numidium_server/physicsparity/baseline.py) still expects a different exterior spawn and a failed headwind check. Both differences predate phase 3. The frozen Jolt replay matched. This comparison checks for regressions against phase 2 and leaves upstream parity differences open.

### Original acceptance criteria

- Run [cell collision loading](../components/esmloader/cellcollision.cpp) against the actual placements in both VFS paths. The [Gamebryo collision loader](../components/nif/collisionloader.cpp) originally approximated collision using visible geometry. The earlier scan of 172 static model paths found 108 with MOPP wrappers and 108 with triangle strips. Inspect the gate and moving wall separately.
- Follow authored collision object, rigid body and shape links. Prioritize the shapes required by the floor, walls, steps, gate and passage. Rebuild meshes in Jolt, check transforms, units, winding, scaling and filters, then cover convex shapes and primitives as encountered. Record any visual fallback per asset. Exclude triggers, markers and intentional non-solids from blocking geometry.
- Use the existing character solver with Oblivion-specific dimensions, eye height, speed, gravity, slopes and step limits in Luau. Test a downward sweep and standing clearance at the marker before admitting the player. Reject unsafe starts with a diagnostic. Check grounding again after network coordinate rounding.

**Pass when** the headless player stands at the verified marker, walks, turns, slides along walls, stops at the locked gate and cannot fall through the floor. Replay a fixed input trace on embedded and dedicated authority. Include steps elsewhere in the cell via a test placement. Fail on missing critical collision or unexplained drift.

## Phase 4 — Attach a client scene and first-person camera

**Implemented for prepared interior sessions.** [NetworkService](../apps/numidium/mwluav2/classes/services/networkservice.cpp) tracks title, preparing, prepared, playing and leaving. The private simulation waits through the intro. The renderer attaches on entry and restores the camera on detach. Phase 5 binds the normal title to the real network service.

- The [TES4 cell adapter](../components/esmloader/tes4cell.cpp) converts cell lighting and light records, including model-less lights, to shared descriptions. [InteriorScene](../apps/numidium/mwrender/interiorscene.cpp) owns OSG nodes, shaders, lighting, frustum and scene attachment. It uses the same model transforms as the physics loader. Changes to replicated placements update the existing nodes and client query geometry.
- [Session.Presentation](../files/data/scripts/numidium-v2/oblivion/session.lua) returns the projection, normal-map suffix and first-person camera function. It uses a 65-degree vertical field of view, 3 and 8192 world-unit clipping planes and the existing 112-unit eye height. These are provisional. The generic presenter supplies accepted angles, validates the eye offset against the shared character hull and updates the camera and sound listener from one pose. It consumes private local steps or the existing multiplayer prediction and reconciliation path.
- [The scene test](../scripts/test_oblivion_scene.py) cancels a queued start and a prepared start, then enters twice, skips the real introduction with Escape and Start, moves to the gate, checks floor and gate raycasts and verifies that input returns to the title and each world scope stops. Run from the repository root with installed data.

```powershell
python -B scripts/test_oblivion_scene.py --numidium build/msvc2026-x64/RelWithDebInfo/numidium.exe --data 'C:\Steam\steamapps\common\Oblivion\Data'
```

The installed cell rendered 389 models and 19 lights. The initial camera was at `(568, -54, 11)` before settling, yaw 1.32921 radians. The center ray hit the uneven floor at Z −105.33. The accepted player stopped around X 362.3 and the gate surface was around X 337.9. Captures with `NUMIDIUM_DEBUG_COLLISION=1` showed the Jolt triangles aligned with the floor, archways and gate. The meshes retain their static poses where animation requires a sequence manager. No original-game view was available for a heading or lighting comparison.

The RelWithDebInfo build and all 22 preset tests passed. The installed-data title and private scene tests passed, as did the Balmora Guild of Mages and Seyda Neen render checks. Two isolated profiles also checked failure recovery and hosting. A forced world UI error after camera attachment detached the scene and restored the title. A loopback host reached the gate at X 362.67, hit its surface at X 337.86 and disconnected cleanly. This did not exercise a second machine.

### Original acceptance criteria

- Replace the fixed startup branch with explicit title, preparing, prepared, playing and leaving states. Keep [application bindings](../apps/numidium/mwluav2/bindings.cpp) safe before a player exists. Pump network updates and [syncWorld](../apps/numidium/mwluav2/classes/services/networkservice.cpp) exactly once per frame during preparation. Retain the renderer initialization resources needed after title startup. Make cancellation and partial initialization unwind to title.
- Split scene initialization from TES3 globals, native gameplay windows and player setup. Attach a first-person camera to the admitted actor's accepted feet and view rotation. Use the shared character hull. Defer body meshes, face generation, equipment and third person. Audit camera, focus, HUD, sound listener and teardown for implicit TES3 player access.
- Build static visuals from local VFS assets keyed to the server's resolved placements. Apply authoritative enable state, doors and changes once. Compare collision overlays with the rendered gate and floor. Check light radii, ambient lighting, texture paths, normals, alpha and camera clipping using the current [render descriptions](../components/render/scene.hpp). Keep OSG and future VSG objects out of network and Luau data.

**Pass when** a test client enters via a real prepared session, captures the view at the marker and the gate, then unloads twice without duplicate geometry, stale callbacks or a graphics dependency on the server. Compare heading to an original-game capture before claiming visual parity.

## Phase 5 — Connect New, controls and return to title

**Implemented for a private session.** Choose New, name the world and confirm Create World. Controller users can accept the suggested name. Escape or Start cancels preparation and skips the new-game movie during playback. The command-line `--skip-menu` path uses the same session lifecycle with the default world name and bypasses the title and intro movies.

- [PlayerControls](../files/data/scripts/numidium-v2/oblivion/player_controls.lua) reads the existing action bindings. The defaults are WASD and mouse or the two sticks. Left Shift changes speed, Caps Lock toggles always-run, Left Ctrl sneaks and E jumps. Controller speed follows stick deflection. Press the left stick to sneak and use the left trigger to jump.
- [PauseMenu](../files/data/scripts/numidium-v2/oblivion/ui/pause_menu.lua) opens on Escape or Start. It suspends private simulation through the scoped input capture. Return to Title and Exit Game require confirmation. Phase 7 adds private save and load actions or shared session information. [HUD](../files/data/scripts/numidium-v2/oblivion/ui/hud.lua) shows the stock reticle and the name of the object under it. Phase 6 connects activation to the reticle.
- The client routes input to the script controller without invoking native player actions. [CameraService](../luau-spec/src/classes/services/CameraService.d.luau) supplies relative look while the native camera object is optional. Text entry uses the existing Luau editor skin when native window skins are unavailable.
- [Title smoke test](../scripts/test_oblivion_title.py) covers unbound and playable menus, invalid names, cancellation, error handling, music and movies. [Scene test](../scripts/test_oblivion_scene.py) covers two private sessions and a separate skip-menu launch. Run both with the installed-data arguments shown in phase 4. A separate disposable SDL test client exercised keyboard, mouse and virtual gamepad input with the stock assets.
- **Verification** — The full RelWithDebInfo build, all 22 CTest tests, both installed-data Oblivion tests and both Morrowind render scenes passed. Escape cancelled an active record load. A subsequent named start reached the gate. A forced missing-cell failure displayed a dialog, and the virtual gamepad started another session, reached the gate and returned to the title. A physical gamepad and remote multiplayer were outside this check.

### Original acceptance criteria

1. In application CLIENT startup, configure `SetStartingCell("ImperialDungeon01")` when sessions are supported. Add a New action to [TitleScreen](../files/data/scripts/numidium-v2/oblivion/ui/title_screen.lua). Collect a valid world name, lock repeated input and call `PrepareNewGame(name)`. Keep Continue, Load and Multiplayer gated independently.
2. Show loading progress. The [Oblivion title](../files/data/scripts/numidium-v2/oblivion/ui/title_screen.lua) already plays `video/OblivionIntro.bik` between `WorldPrepared` and `EnterWorld()`, with Escape and gamepad Start routed through the shared video sequence. The [title test](../scripts/test_oblivion_title.py) supplies session events for isolated playback checks. Verify the naming dialog, playback, cancellation and return to title with a live session. Do not replay the four startup videos.
3. Implement `StartControls`, `StartPauseMenu` and `StartWorldUI`. Use `InputActionService`, `PlayerControlService.InputStep` and `RequestMovement`, plus `CameraService.LookInput` and `Rotate`. Bind controls once and suppress them while loading, paused or in a modal. Mount a minimal crosshair and focus prompt only in the admitted world UI.
4. Preserve `Session::advanceLocal` for immediate private movement. Use [Prediction](../components/network/prediction.cpp) and reconciliation for hosted and remote clients with the same movement policy. Never drive a second simulation from the camera.
5. Cancel preparation through `Disconnect()`. Handle `ConnectionFailed`, `Disconnected`, `WorldLeft` and scope `Stopping` without double cleanup. Restore focus, cursor, music and title video on return. Surface errors in the existing Luau dialog. Test a second New after both failure and normal exit.

**Pass when** keyboard/mouse and controller both complete the first playable milestone. Update [the title smoke test](../scripts/test_oblivion_title.py) to cover both title-only and playable profiles. Exercise skip-menu startup through the same session path.

## Phase 5.5 — Simulate movable objects and articulated scenery

**Implemented for the prison.** [Oblivion session rules](../files/data/scripts/numidium-v2/oblivion/session.lua) select clutter, weapons and props on authored layers 4, 5 and 10. They set gravity, settling and the actor contact radius and speed cap. The latter two are initial tuning values. Morrowind opts out by default. This uses the trusted v2 session module without adding public script methods.

- **A. Import** — Preserve rigid-body identity, node transforms, mass, motion, layer, material response and joint frames alongside collision shapes. The prison chains are one static record with four anchors and 28 moving links. A record category alone cannot decide mobility.
- **B. Simulation** — Let the selected Luau session opt into supported motion, layers, gravity and initial settling. Integrate on the authoritative fixed tick with Jolt. Leave unsupported assemblies intact, keep fixed scenery solid and reserve keyframed bodies for scripted motion.
- **C. Contact** — Drive kinematic proxies from accepted actor positions. Let scripts set contact size and speed limits. Walking into the jug, cup, skull or bones should displace them without making them permanent obstacles.
- **D. Presentation** — Replicate stable placement and node poses, interpolate snapshots and update rendered geometry and focus queries together. No client authority over impulses.
- **E. Articulation** — Connect authored ragdoll joints and drive the individual model nodes. Check all four anchors remain stationary and links stay attached during contact.
- **F. Lifecycle** — Preserve motion across scene eviction and SQLite checkpoints. Verify pause, fresh entry, snapshot recovery, collision alignment and Morrowind regressions. Keep activation, pickups and travel separate.

The [collision importer](../components/nif/havokcollision.cpp) reads the motion type even when the base record is STAT. Fixed and keyframed bodies stay out of free simulation. The no-settle reference flag lets a movable object sleep until contact. The [Jolt backend](../components/physics/backend/jolt/scene.cpp) computes inertia from the collision geometry and authored mass. It approximates ragdoll limits with symmetric swing cones and authored twist limits. Assemblies with unsupported joints, including the mixed hinge and ragdoll rope bucket, keep their original collision as a unit. This phase covers contact. Grabbing, inventory transfer and activation remain separate.

[WorldSession](../components/network/worldsession.cpp) advances physics at 60 Hz after actor movement, with two solver substeps. It stores node poses, velocities and sleep state in SQLite. Clients receive poses on the existing 20 Hz snapshot cadence. Protocol 46 requires matching server and client builds. [SceneView](../apps/numidium/mwluav2/sceneview.cpp) shares interpolation between the visible model and query scene. Private pause suspends physics.

**Checks** — Run the [interior test](../apps/components_tests/esmloader/testinteriors.cpp) with the installed master as shown in phase 1. Check the chains (`00085A45`), tan jug and cup (`0001FC18` and `0001FC19`), skull and bones (`0001FC0F` through `0001FC12`). From the starting position, turn toward the chains, run at the longest chain and back away. The cuff swings while the anchors stay in place. Inspect the reticle as the cuff moves past it. Compare forces and damping with the original game when measurements are available.

**Verification** — The stock prison test drove the accepted player into the lowest chain. Its pivot moved 73.28 world units and the maximum joint gap was 1.17 units. Separate contact tests displaced the jug and skull. The private and loopback clients received the six loose props and all 28 link poses. SQLite restored the moving assembly, and eviction and re-entry retained its state. The full RelWithDebInfo build, all 22 CTest cases, two private graphical sessions, direct startup and Morrowind render checks in Balmora and Seyda Neen passed. A separate graphical run showed the cuffs swinging after the player backed away. Remote internet play and comparisons against the original Havok simulation remain untested.

## Phase 6 — Make the passage and travel interactive

**Implemented for the prison.** Activate while facing the starting gate to see the lock message. The player cannot open the secret wall. The stock switch script checks for Renote and a character generation stage below 19. The escort and quest runner are still pending. Only the test server supplies the authorized actor ID. There is no player-facing override.

- [Oblivion session policy](../files/data/scripts/numidium-v2/oblivion/session.lua) chooses reach, door actions, script permissions, the linked placements and the ten-second Forward track. [HUD](../files/data/scripts/numidium-v2/oblivion/ui/hud.lua) submits the hit through [ActivationService](../luau-spec/src/classes/services/ActivationService.d.luau), displays rejection feedback and plays VFS sounds for successful activations. Normal door sounds come from DOOR and SOUN records. The switch triggers the secret wall sound once.
- [Cell collision](../components/esmloader/cellcollision.cpp) samples the NIF rigid channels at 60 Hz. The bed lowers first. The pivot starts after 5.46 seconds and reaches its open pose at 10 seconds. [WorldSession](../components/network/worldsession.cpp) validates the pair and advances both references on one clock, including pauses for actors. Existing motion snapshots carry direction and progress rebased to the receiving client. [SceneView](../apps/numidium/mwluav2/sceneview.cpp) updates visible nodes and query bodies from the same sample. Particle channels and the scripted return sequence remain outside this phase.
- Each XTEL uses the source coordinates and yaw in the destination reference's cell. The authority checks authored and rounded standing positions before committing. A failed trip keeps the actor in place. The client waits for the completed region snapshot and resets movement prediction, including for a same-cell trip. Network protocol 47 adds distinct lock and progression rejections. Rebuild the client and server together.

**Verification** — The [installed-data tests](../apps/components_tests/esmloader/testinteriors.cpp) cover the gate, out-of-reach and occluded targets, direct wall rejection, one authorized opening, obstruction and resume, a mid-motion snapshot, walking through the passage, an occupied arrival and the three round trips. A second loopback client stayed in the original cell during the trip to ImperialDungeon02. [Graphical checks](../scripts/test_oblivion_scene.py) exercise gate rejection and the private two-way trip, including floor queries after scene replacement. The stock switch is occluded from the player positions tested. The headless test places an authorized actor on the switch side for the activation, then uses normal character movement to traverse the stock opening. For a separate graphical check, a disposable plugin moved only the switch 23 units toward the room. The wall rendered closed at two seconds, pivoting at seven and open at eleven, with the client ray clearing the passage at nine seconds. The full RelWithDebInfo build, 22 CTest cases and the Balmora and Seyda Neen render checks passed.

A live mid-motion join and persistence through restart belong to phase 7. When implementing the escort, verify the stock switch's intended activation position and scripted trigger. Do not grant players a range or line-of-sight exception.

**Phase criteria**

- Route focus and intent through the existing activation path. Distinguish the [session CLIENT request and SERVER handler](../luau-spec/src/classes/services/ActivationService.d.luau) from the world UI's presentation signals. Validate target, cell, reach, line of sight, lock and progression on the server. Show the rejection reason in Luau.
- Implement the switch and secret wall as a server-owned state transition. Replicate start tick, direction and progress so collision, visuals, sound and late join agree. Use a test-only authorized trigger until the escort can operate it. Keep the gate locked under normal starting conditions.
- Test same-cell XTEL first, then a permitted round trip to `ImperialDungeon02`. Use the source XTEL arrival transform, resolve the target reference's owning cell, validate clearance, wait for the destination snapshot and reset prediction. Preserve the last safe pose on failure. Test the separately scripted `ImperialDungeon04` link independently.

**Pass when** an authorized transition opens a traversable passage exactly once, a blocked action cannot bypass it, and travel works both ways without duplicate actors, stale collision or a second client moving involuntarily.

## Phase 7 — Prove persistence and multiplayer

**Implemented for the prison.** [Saves](../files/data/scripts/numidium-v2/oblivion/ui/saves.lua) offers named manual saves and confirmed overwrites in the private pause menu. Load selects a world and a snapshot. Continue resumes the latest private world without replaying the introduction. The list checks the file order and account. The server verifies the full fingerprint before restoring a scene. Replica saves use text metadata and omit the native renderer's thumbnail.

- The [Oblivion session rules](../files/data/scripts/numidium-v2/oblivion/session.lua) require matching content and a final checkpoint on shared shutdown. Private worlds publish only through the existing save path. Character positions use the existing whole-unit roster. Doors, the passage and prop poses belong to the world. A saved moving wall restores at its committed endpoint, while a client joining a live world receives the current motion. Escort and travel permissions expire with the session. The visited cell list uses the CharacterWorld scope. No quest stage is inferred from visiting a cell.
- [Multiplayer](../files/data/scripts/numidium-v2/oblivion/ui/multiplayer.lua) offers local hosting, configurable listen address and port, join by numeric address or localhost, masked invite entry and account-specific character selection. A private game can only be hosted as a separate copy. The shared pause menu shows session information and lets the host copy an invite. Simulation continues while a shared menu is open.
- [Graphical session checks](../scripts/test_oblivion_sessions.py) use separate user directories and the installed assets. Run with the same `--numidium` and `--data` arguments as [the scene check](../scripts/test_oblivion_scene.py). The guest moves and reconnects while the host keeps the menu open. The [headless checks](../apps/components_tests/esmloader/testinteriors.cpp) cover two accounts, content mismatch, a late join during wall motion, conflicting revisions, isolated discovery, restored collision and a server restart with the two players in different cells. The tests stage the escort or unlock a travel door only in their own fixtures.
- Phase 7 established replicated state and movement. Phase 8 adds the opening cast and a shared prisoner outfit for remote characters. Appearance customization and remote internet testing remain outstanding.

**Verification** — The installed-data tests restored the private camera at `(534, -54, 13)` with yaw `-1.5708` after both a process restart and an in-game load. In the two-client loopback test the host started at `(568, -54, 11)` and the guest at `(616, -54, 6)`. The guest rejoined at `(637, 31, 2)` with yaw `0.25` while the host menu stayed open. These are camera positions in individual test runs. The headless restart checks compare the saved feet against the live fractional coordinates within one world unit. Morrowind's Balmora Guild of Mages and Seyda Neen rendering checks passed.

### Original acceptance criteria

- Reuse [SQLite world storage](../components/network/worldstore.cpp), existing character identities, fingerprints and [SaveService](../luau-spec/src/classes/services/SaveService.d.luau). Persist cell, pose, facing, reference changes and progression at their proper world or character scope. Restore state before showing the scene. Keep private worlds and hosted copies separate.
- Test private save, restart, resume and incompatible content. Then test host plus guest and two dedicated clients, including simultaneous spawn clearance, reconnect, late join during wall motion, conflicting activation and a client travelling alone. Private pause must never freeze a shared world.

**Pass when** both clients converge, independent character positions survive restart, and a mismatched installation fails cleanly. Enable Continue, Load and Multiplayer only as each corresponding flow passes.

## Phase 7.5 — Isolate saves by game

- [game_identity.lua](../files/data/scripts/numidium-v2/game_identity.lua) maps base filenames to stable IDs. The client and standalone server embed the same trusted Luau v2 table at build time. Register alternate filenames under the same ID and rebuild both binaries. An unregistered standalone uses its first master filename. Conflicting registered IDs are rejected.
- [game.lua](../files/data/scripts/numidium-v2/game.lua) selects startup through `ContentService.GetGameId()`. SaveService and NetworkService expose `GameId` and only list the active game. Changed plugins still use Morrowind's compatibility path. Oblivion still requires a matching fingerprint.
- [WorldStore](../components/network/worldstore.cpp) stores `world.game_id` in SQLite format 7. For versions 1–6 the [save reader](../components/network/campaign.cpp) derives the ID from the saved file list. Browsing does not migrate a database. Private migration is published on save, and shared worlds migrate on restore. Loading an old snapshot leaves it intact.
- The engine checks direct world and snapshot IDs, including hosting a private copy, preview, overwrite and deletion. The server validates again before restoring. Catalogues omit saves whose game cannot be established, including conflicting metadata.

**Verification** — Copies of Phase 7 Morrowind and Oblivion saves shared a test profile. Each game listed its own world, rejected a direct load of the other game, resumed its version 6 snapshot and saved in version 7 while preserving the old snapshot. [Isolation tests](../apps/components_tests/esmloader/testinteriors.cpp) cover swapped slots, inconsistent manifests and private and dedicated migrations. [Oblivion session tests](../scripts/test_oblivion_sessions.py) exercised restart and loopback reconnection. Morrowind passed the Balmora Guild of Mages and Seyda Neen checks.

**Pass when** both games share one profile without exposing each other's saves, a direct foreign load fails cleanly, and legacy private worlds, snapshots and hosted copies still work.

## Phase 8 — Build the scripted opening

The checkpoint is the first ambush chamber in ImperialDungeon01, before combat. After the intro ends or is skipped, a new character starts on the character sheet with the cell door behind the portrait. Enter a name, choose sex and race, and confirm. The server enables movement, looking and activation after it accepts the profile. Returning characters with a saved profile skip the sheet. Take a few steps toward Dreth to satisfy his distance check. Stand clear of the door. Approach Uriel and press Activate when prompted. Ask about prison and finish the audience. Follow the party through the sliding wall and down the stairs. The wall remains open so late joiners can follow.

### Installed records and Luau ownership

| Stage | Evidence in Oblivion.esm | Implemented behavior |
| --- | --- | --- |
| 5–9 | Charactergen (QUST 0002466E), Valen Dreth (ACHR 0001FC43), CharGenTaunt2 | The tutorial journal and player distance enable Dreth’s script. Each player has a separate profile. |
| 10–15 | ACHR 00032A15–18, PACK 00032AE8–EB and 00032B14–19, CharGenMain and CharGenVoice | Renault, Glenroy, Baurus and Uriel follow the cell PGRD to authored markers. The door opens after all created players in the cell stand back. |
| 16–17 | CGEmperorScript, GREETING INFO 0002AD84 and CGEmperor01–04 | The server checks the sender, cell, proximity and current response. It stores each player's audience separately. The first completed conversation advances the party. |
| 18–20 | CGPrisonSecretWallSwitchSCRIPT (SCPT 0004E90E), linked ACTI pair, CGMarkerC destinations and wait packages 0001513C–3E | The captain starts the mechanism. The party waits for motion to finish, then walks to the chamber. A blocked actor retries navigation without teleporting. |

### TES4 script execution and ownership

1. The [record reader](../components/esmloader/tes4index.cpp) indexes SCPT, QUST, PACK and dialogue fragments. SCDA bytes keep their local SCRO and SCRV operand ranges. Record keys use the effective plugin load order.
2. The [C++ interpreter](../components/obscript/interpreter.cpp) decodes event blocks and executes bounded expressions, assignments, calls, returns and conditional branches. It runs inside a trusted server call. The format and opcode layout differ from MWScript. Neither clients nor saves supply executable code.
3. The [native runtime](../components/obscript/runtime.cpp) binds instances and caches code per record. Its scheduler dispatches events and isolates a failing block to its instance. Native persistence stores locals by owner. [Quest policy](../files/data/scripts/numidium-v2/oblivion/obscript/quests.lua) tracks completed stages.
4. The [command table](../files/data/scripts/numidium-v2/oblivion/obscript/commands.lua) registers world operations through the server-only [OBScriptService](../luau-spec/src/classes/services/OBScriptService.d.luau). The native dispatcher routes calls and deduplicates warnings. Unrecognized predicates cannot select either branch. Unsupported action commands can still leave a script incomplete.
5. The [package evaluator](../files/data/scripts/numidium-v2/oblivion/obscript/packages.lua) selects applicable PKID entries, resolves targets and dispatches package and activation events. Movement uses the pathgrid and navigation mesh. Follow and arrival handling are approximations.
6. The server evaluates INFO conditions, sends the selected line and runs result fragments. The [client](../files/data/scripts/numidium-v2/oblivion/speech.lua) maintains per-speaker playback, lip tracks, expressions and gaze. Playback acknowledgement can shorten an estimated timer within bounds.
7. The server validates the audience against linked topics and stores private dialogue variables per character and world. Completing the conversation resumes the shared quest. The client displays the supplied links and sends back a topic key.
8. [Door animation](../components/esmloader/cellcollision.cpp) uses authored Open and Close clips, independent part poses, durations and text keys. Jolt and the replicated scene share normalized progress. Untracked doors keep the existing swing fallback.
9. The [opening coordinator](../files/data/scripts/numidium-v2/oblivion/opening.lua) runs this subset through stage 20. It still selects the quest, initial greeting and several placed references, approximates the stand-back trigger by distance, and coordinates gate access and escort timing. The switch and moving wall retain an explicit link in session policy.

For playtesting, filter the authority log for `SERVER OBScript`. Warnings include the source record and, where applicable, the owner, event, quest stage, entry, function name and numeric opcode. A repeated issue is reported once per source and execution context in a simulation. Event warnings at load time identify unsupported handlers. Command warnings indicate code that actually ran. A failed condition can also mean its referenced quest is outside the active simulation.

Test from a new game. Older snapshots from the hand-scripted sequence lack the original scripts’ local values. Extending coverage requires general cell event registration, trigger geometry, package schedules and more commands and conditions. Avoid adding per-dialogue line queues or duplicating a script in Luau.

## Character creation references

The [character sheet](../files/data/scripts/numidium-v2/oblivion/ui/character_creation.lua) uses the layout of `menus/chargen/race_sex_menu.xml` in the stock Misc archive. The [theme](../files/data/scripts/numidium-v2/oblivion/ui/theme.lua) resolves the artwork through the VFS. The title ornaments and separator come from `textures/menus/stats`. The shared arrow pair, `horizontal_scrollbar_parts.dds`, `horizontal_scrollbar_line.dds`, `all_general_scrollbar.dds` and long button states come from `textures/menus/shared`. The stock prefabs `horiz_floating_scroll.xml`, `vertical_scroll.xml` and `button_long.xml` give the crop rectangles. Race descriptions come from RACE/DESC in the active plugin set.

The [appearance policy](../files/data/scripts/numidium-v2/oblivion/appearance.lua) maps 55 symmetric shape and 33 texture axes from `facegen/si.ctl`. Keep the numeric keys stable for saved characters. Change the category lists to adjust the visible grouping and order. The Shape category list and first six Nose rows follow the supplied screenshots. Other groupings, Hair options, Reset confirmation and randomization ranges remain provisional until compared with the original menus.

## Interior and portrait lighting

The TES4 loader carries cell fog clipping and directional fade plus each placed light's fade, cone angle, falloff and shadow flag. In the stock Imperial Prison, four fixtures are spotlights. The [Oblivion profile](../files/data/scripts/numidium-v2/oblivion/startup.lua) enables their cones and allows up to two shadow maps when the player's shadow settings permit them. It scales each placed fixture's authored radius by 1.55 and selects quadratic attenuation and motion for flickering lights. Omitting those options preserves Morrowind's radius settings, attenuation and fixed light positions.

The character sheet supplies a warm, camera-relative point light through `CameraService:SetActorPreview`. The client owns the light independently of the actor's outfit and removes it when the preview closes. It never becomes a saved or replicated object. The light placement, intensity, hair highlights and HDR settings are visual estimates from the supplied screenshots. Compare them with the same race, hair and exposure when tuning further.

### Interior global illumination

The first seven stages below describe the initial interior implementation at commit 66550c0f4f. The current renderer replaces its surface and transport model in phases 8–14. The calibration aims for a warm torch pool and cooler window light in the character's cell. It does not attempt to reproduce another renderer's exact exposure.

1. **Light calibration.** The Luau profile chooses an ambient floor of 0.085 per channel and scales ambient and directional light by 1.3. The placed-light reach adjustment leaves the preview lamp alone. The shared defaults keep both multipliers at one and the floor at zero.
2. **Surface data.** [VsgBounce](../apps/numidium/mwrender/vsgbounce.cpp) groups opaque model triangles into a world-aligned 32 × 32 × 20 grid. Each occupied cell stores area, average normal, approximate texture colour and emission. Objects behind the camera still participate.
3. **Transport.** The [compute shader](../apps/numidium/mwrender/shaders/bounce.comp) evaluates light at the surfaces, adds a second diffuse reflection between patches and gathers the result in free space. Occupied cells attenuate rays. Vulkan barriers separate the passes and publish the result to fragment shaders.
4. **Changes in the room.** The field accepts up to 128 intersecting lights including placed cones, flickering lamps and lights in the actor and effect scene. Moving doors, rigid parts and visibility changes subtract old samples and deposit replacements. Replacing the scene, scrolling the grid or changing its resolution resets history.
5. **Characters.** Skin, clothing, equipment and hair sample the same interpolated light as the room. Skinned actors, blended surfaces and cutouts do not act as solid blockers in the grid. Small objects and thin walls can lose detail or leak light.
6. **Air.** The volume pass uses the field for diffuse haze alongside direct local scattering and occlusion. Authored beams remain visible. Turn down BounceScattering to reduce the indirect contribution to air independently.
7. **Budget.** Off releases the field. Low, Medium and High use 64, 48 and 32 world units per cell and 6, 18 and 26 ray directions. Higher quality covers a smaller region. Stable inputs stop dispatching after convergence. Without a graphics queue supporting compute, or with the direct rendering diagnostic enabled, lighting falls back to the other profile effects.

In that revision Oblivion chose Medium on Default and High on Enhanced. Morrowind opted out. Use **F2 → Indirect → World bounce** to compare levels. The setting is local to the client.

Run `python scripts/test_vsg_shaders.py --numidium build/msvc2026-x64/RelWithDebInfo/numidium.exe --oblivion "<stock Data directory>" --bounce`. This fixes the camera, pauses gameplay, disables eye adaptation and compares all three tiers against Off. It then repeats a forward and reverse sweep with steady lights and varying light radii. The test samples 260 frame times per tier and condition after warm-up. The separate `--volumes` test isolates scattering and occlusion.

On the RTX 3080 at 960 × 720, an uncapped RelWithDebInfo run measured the following whole-frame times in milliseconds. This scene does not measure exterior travel or the cost of loading new geometry.

| Quality | Fixed median | Fixed p95 | Varying median | Varying p95 |
| --- | ---: | ---: | ---: | ---: |
| Off | 0.707 | 0.871 | 0.662 | 0.754 |
| Low | 0.671 | 0.831 | 0.825 | 1.224 |
| Medium | 0.661 | 0.766 | 0.816 | 0.945 |
| High | 0.669 | 0.782 | 0.857 | 0.979 |

A second isolated run measured 0.666, 0.779, 0.818 and 0.862 ms with varying radii in the same order. A run overlapping a filesystem scan varied from 0.978 to 1.335 ms and reversed the tier ordering. Use isolated repeated runs for comparisons. The small differences with fixed lighting are within run-to-run variation.

The mean absolute change from Off was 0.92, 2.83 and 2.44 channel levels of 255. Returning to Off restored every sampled channel. Quality affects sample density and coverage, so the brightness change need not increase with quality.

### Directional irradiance and exterior lighting

8. **Geometry.** [VsgBounce](../apps/numidium/mwrender/vsgbounce.cpp) submits batches of up to 1,344 transformed triangles to a GPU buffer. The [compute shader](../apps/numidium/mwrender/shaders/bounce.comp) tests triangle overlap against cell boxes and stores up to six oriented surface patches per cell. Each patch carries the main slope, plane offset, material colour, emission and coverage. The CPU handles placement selection and transforms. It no longer deposits barycentric samples.
9. **Visibility.** Each occupied patch and directional probe uses a cosine-weighted hemisphere of rays. The solver caches the first surface and distance along each ray and measures the fraction that escape towards the sky. Changing the lights reuses those links. The solver evaluates incident light and exchanges diffuse energy twice. Vulkan barriers separate the writes and reads.
10. **Probes.** A 16 × 16 × 10 lattice stores six signed directions at each point. The fragment shader interpolates the eight nearest probes, weights the directions by the surface normal and attenuates samples beyond the mean visible distance.
11. **Receivers.** Opaque geometry reconstructs incoming light at the visible fragment position and rejects patches outside the receiver plane. Actors, hair and equipment use a separate material flag and directional probes at skin depth to avoid inheriting the nearest wall's orientation. Both paths run in the VSG forward pass. There is no extra screen-space actor texture or depth prepass for this field.
12. **Emission.** Animated materials and additive particles contribute up to 64 area emitters alongside the 128 direct sources. Groups of up to 16 live sprites use projected area, colour and opacity. The shader uses spherical approximations and traces occupancy toward the emitter. The same field lights indoor haze and outdoor ground mist. Individual sprites and skinned limbs do not occlude other sources.
13. **Exteriors.** Terrain tiles and solid paged models supply world geometry. Ambient, sky, sun and local lights follow the live environment. The field wraps in world coordinates. Scrolling updates the incoming slabs and preserves the overlap. Separate dirty masks select cells to voxelize and the larger set of rays that can reach changed cells. Quality switches and long teleports reset the field.
14. **Cost and presets.** Steady inputs stop dispatching after convergence. The GPU cache scales with the ray count. F2 → Indirect → World bounce selects Off, Low, Medium or High. Oblivion uses Medium on Default and High on Enhanced. Morrowind uses Off on Default and Medium on Enhanced. The Luau game profiles own these decisions. A graphics queue without compute support falls back to the existing lighting paths.

The 32 × 32 × 20 volume supports up to 122,880 surface patches and 2,560 probes. Its bounded range, averaged textures, coarse blockers and limited representation of overlapping surfaces can produce light leaks. The field fades at the edges. High has finer spatial detail and a shorter range. Clockwork's buffers, graph and screen-space filtering differ, so comparisons should use matched exposure, time, materials and camera positions.

#### Verification on an RTX 3080

The Oblivion profile uses a 1.55 fixture radius multiplier, 0.105 interior floor and 1.75 world bounce strength to bring out the stonework while preserving separation between torchlight and window light. The exterior solver accounts for open sky both at receivers and at reflecting surfaces.

The table gives median whole-frame times in milliseconds for fixed and moving views in the Imperial Prison (960 × 720) and Balmora (FPSTest, 1920 × 1009). Each scene ran separately. Cache sizes exclude input buffers, alignment and CPU staging. These timings include work outside the lighting passes.

| Quality | Cell size, interior / exterior | Rays per direction | GPU cache | Prison fixed / moving | Balmora fixed / moving |
| --- | --- | --- | --- | --- | --- |
| Off | — | — | — | 0.686 / 0.697 | 3.732 / 3.616 |
| Low | 64 / 128 | 16 | 15.0 MiB | 0.803 / 0.879 | 4.651 / 4.507 |
| Medium | 48 / 96 | 32 | 23.4 MiB | 0.800 / 0.880 | 4.392 / 4.484 |
| High | 32 / 64 | 64 | 40.3 MiB | 0.802 / 0.906 | 4.650 / 4.544 |

[Shader tests](../scripts/test_vsg_shaders.py) with `--bounce` cycle Off → Low → Medium → High → Off. In both scenes the final Off capture matched the first at every sampled pixel. The [streaming test](../scripts/test_vsg_streaming.py) with `--check-bounce --snapshot FPSTest --seconds 18` crossed from (-3, -3) to (-3, -2) with one full build and 17 incremental updates. The first update after the initial 26,913 triangles submitted 1,581 triangles. The Autosave route stayed in (-2, 6), so it did not verify a cell crossing.

### Hair rendering

The stock player record selects hair 0x90475 (Loose), length 0.5 and RGB (75, 50, 25). The default Brown swatch uses that color. Saved profiles retain their stored RGB values. The stock Imperial preview uses `style05.nif` with 1,672 vertices and 2,309 triangles. Its neutral mesh has artist-authored normals and a single UV set. Most normals agree with triangle winding. The original HAIR2 shader parameter tables identify diffuse, normal, height, anisotropy and layer samplers. The compressed archive contains `textures/effects/aniso.dds` with an angular response in alpha. The single-channel detail in `grey_hh.dds` and the finer RGBA pattern in `grey_hl.dds` suggest height and layer roles respectively. Those suffix assignments and the lighting equation are interpretations of the assets.

[Actor rules](../files/data/scripts/numidium-v2/oblivion/actors.lua) opt individual attachment models into strand shading for both the portrait and NPCs. The engine bends existing normals with the morph and derives the fibre axis from the longitudinal UV direction. It uses the two auxiliary material slots for the response lookup and packed strand details. Missing companions fall back to an analytic highlight, neutral height or zero layer coverage. The diffuse map retains control of alpha and shadow coverage. For blended static hair, a depth-writing draw covers opaque strands at 90% alpha and above. The sorted draw blends the remaining edges. Ordinary materials use the existing shading path.

Run `scripts/test_oblivion_opening.py` against the stock archives to exercise the actor policy, all playable races, hair changes and snapshot restoration. For a visual check, compare the original Imperial facing forward and turned roughly 27 degrees. Inspect the right crown, the hair behind the ear, the thin strands over the forehead and the silhouette against the gate. Compare a darker and a lighter color under the same lights. Verify the material also responds to side and rear lighting with the preview light moved in an isolated test profile.

## Oblivion parity follow-up

- Phases 7 and 8 add facial textures, hair, age and a live character preview. The [appearance policy](../files/data/scripts/numidium-v2/oblivion/appearance.lua) shares the ten playable races, valid hair and eye choices, defaults and control ranges between the menu and server. The server resolves the chosen records and saves the appearance with character identity. Older profiles can omit the appearance table. The renderer combines EGM geometry, EGT color data, CTL slider directions and available TRI hair morphs. Age detail uses the nearest available decade in the stock 10–60 range.
- Phase 9 selects map, sound and weather regions separately from exterior cell records. Luau can look up exterior metadata through RecordService. Object paging changes target the owning worldspace. This does not create a playable exterior session or simulate TES4 weather.
- Phase 10 uses the default landscape layer for missing base records and skips missing overlays and overlays that repeat the base.
- Phase 11 uses the animation tests for synthetic FaceGen, region and terrain cases. Run the actor, dynamic collision, interior, travel, opening and paging scripts against clean game data. For Oblivion, use the stock master, archives and videos without loose replacers. A mod that depends on a native script extender can leave a diagnostic texture at the stock head path.

The opening test checks the CharGenTaunt2 conditions across 20 race and sex combinations, overlapping speech on the stairs, facial tracks and Baurus addressing the player exactly once at the passage. The native Luau runtime tests exercise invalid and truncated SCDA, event filters, assignment and unknown predicates without installed game data.

Use [test_oblivion_opening.py](../scripts/test_oblivion_opening.py) with the same --numidium and --data arguments as the scene test. It operates the production controls in disposable resources, saves through SaveService and reopens the snapshot in a second process. The installed-data [interior test](../apps/components_tests/esmloader/testinteriors.cpp) exercises invalid requests, a guest joining during the audience, movement and SQLite restoration.

**Verified with the stock master.** The graphical run saved stage 20 with the player in the cell and restored their name, audience, open wall and escort in a fresh process. Uriel reached approximately (42, 2047, -639). In the server test both characters walked through the open wall, down the stairs and into the chamber with ordinary movement inputs before restoration. The graphical host and guest session checks cover networking separately. A full two-client playthrough with both cameras following the escort remains a manual check.

**Pass when** a new character can reach the next agreed tutorial checkpoint through normal play, save and resume there, and repeat with a guest without test triggers. A walkthrough of the entire escape and Tamriel exterior streaming are separate milestones.

## Delivery and regression checks

- **Next change** — Plan the first ambush, combat and equipment before advancing beyond stage 20. Decide how later arrivals cross the passage before implementing stage 22 closure.
- **API boundary** — Use the existing [RunService](../luau-spec/src/classes/services/RunService.d.luau) events and service methods first. Clarify which services exist at `EngineReady` for title-only profiles. If presence alone cannot indicate readiness, propose a read-only session capability before expanding the API. Keep native bindings, `luau-spec/src`, service availability tests and [packaged modules](../files/data/CMakeLists.txt) synchronized. Never put prison IDs in generic engine code.
- **Automated gates** — Extend the [physics](../apps/numidium_server/testphysics.cpp), [scripting](../apps/numidium_server/testscripting.cpp), [connection](../apps/numidium_server/testconnection.cpp) and [persistence](../apps/numidium_server/testpersistence.cpp) suites with synthetic data. Run `cmake --build --preset relwithdebinfo` and `ctest --preset relwithdebinfo`. Preserve Morrowind new game, movement, activation, saves and [render baselines](../scripts/test_render_baseline.py).
- **Local verification** — Keep installed game data read-only. Put profiles, traces, captures and generated fixtures under `ai-tests/`. Record authoritative feet, heading, grounded state, scene counts, rejected placements and corrections at each checkpoint. Compare live heading and lighting against an original-game capture, then repeat the gate check with player input.
