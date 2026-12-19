# Moving Project Numidium scripting to CLIENT and SERVER

Use Lua API v2 for all new work. Retire the legacy OpenMW Lua API in both single-player and multiplayer once its required behavior has replacements. This updates the compatibility direction in [the earlier plan](scripting-api-and-multiplayer-plan.md). Keep the [network prototype](headless-multiplayer.md) and [persistence work](multiplayer-persistence.md). Resume general persistence bindings after the new runtime can identify the calling package, world and character.

**Start with the bundled game, then grow v2 with each working feature.** Inventory the first-party scripts, the native callers that expect an action to finish, and the state they save. Add small v2 capabilities as a real script needs them. A legacy wrapper, stub or extension point alone is insufficient reason to reproduce an API. Keep native engine operations available while moving game rules to Luau.

## Checkpoint after revised batch 7A

Batch 7A covers the minimum UI support for gameplay windows. Action sampling, camera and actor controls remain to be migrated. Most gameplay and the Scripts settings bridge still run through legacy code. No compatibility layer is required for previous unreleased multiplayer or v2 designs. Preserve original OpenMW saves and the gameplay outcomes below.

- [Client](../apps/numidium/mwluav2/client.cpp) starts one application CLIENT VM. It loads the trusted [manifest](../files/data/client.nscripts.in) from installed resources. CMake lists the bundled private modules there. An ordinary content manifest cannot opt into privileged UI or network services.
- [LoadingView](../apps/numidium/mwluav2/loadingview.cpp) runs the standalone loading script in that VM with its own UI layer and a small set of services. The main thread pumps progress while the worker reads plugins. Nested draws skip entry while Luau is busy.
- [Content preparation](../apps/numidium/mwluav2/contentpreparation.cpp) takes the store between file loading and validation. The [TES3 recipe](../files/data/scripts/numidium-v2/morrowind/content_defaults.lua) receives read-only inputs and produces frozen drafts. CMake embeds the same source in the client and server. The client applies the drafts before remaining mod LOAD handlers and store setup. The server builds a private snapshot from its own ordered GMSTs before starting world scripts. The headless loader still models only an interior door and player movement. It has no full simulation store or client graphics configuration.
- [Runtime](../components/luav2/runtime.hpp) scopes share a VM but isolate services, package imports, module caches and subscriptions. Each trusted menu entry starts once after UI initialization. [SessionScripts](../components/network/sessionscripts.cpp) attaches a separate CLIENT scope after character admission and releases it on disconnect. The embedded and standalone server each have their own SERVER VM. Stopping fires once per successfully started scope.
- [PrivateWorld](../apps/numidium/mwluav2/privateworld.cpp) starts a fresh SERVER before new game callbacks or the first gameplay save record. It reads v2 entries from the ordered content manifests and resolves source through the VFS. The native world remains the simulation. SERVER receives an unpaused heartbeat after its update. The application CLIENT keeps rendering during pause.
- [PrivateSession](../components/network/privatesession.cpp) uses [PlayerRoster](../components/network/playerroster.cpp) for the same character checks as multiplayer. Its in-process selection and assignment are scoped to one world. Admission waits for the native player. Session scripts can read `MultiplayerService.IsPrivate`. The local account is temporary. New saves carry world and character UUIDs in an optional `V2ID` record following `SAVE`. Older saves receive IDs on load that persist on resave. No script heap or multiplayer account is stored.
- `MenuService.ReturnToTitle()` requests cleanup on the next state update without autosaving. The session CLIENT stops before SERVER receives PlayerLeft and Stopping. The application UI survives. Hosting and joining require leaving private play first. No menu button was added.
- Tested a private save, return to title, reload and second return with matching IDs. Also tested an older save, interrupted startup, repeated world replacement and pause with CLIENT frames but no SERVER ticks.
- [ActivationService](../components/luav2/activation.cpp) uses [ordered handlers](../files/data/scripts/numidium-v2/activation.lua) and a [TES3 default rule](../files/data/scripts/numidium-v2/morrowind/activation.lua). A nil return passes to the next handler. Reject and Handled skip the native action. Standard requests it. Errors and invalid decisions reject the action. No Lua state is rolled back.
- [Private activation](../apps/numidium/mwluav2/activation.cpp) migrates unscripted, unlocked, untrapped TES3 swinging doors. The player focus ray checks reach. AI uses simulation calls and MWScript stays synchronous. Requests from private CLIENT scripts must match the current focus. The first-party legacy activation handler still receives other objects.
- [Activation requests](../components/network/activationprotocol.hpp) send target, observed revision and sequence. The connection supplies the actor. The server validates before calling handlers, sends the outcome privately and publishes committed changes separately. Headless play still uses one door and a 2D movement plane relative to it. Target IDs are opaque within each session. Other target types and rendering remote changes in a graphical world remain future work.
- Verified Balmora reference 56722 through the Space key and CLIENT requests. Rejected and handled decisions skipped the native action. The standard action produced an opening door in the save. Two network clients and a late joiner observed the committed revision. The fixture covers errors, competing requests, replay, range and private feedback.
- Verified the RelWithDebInfo client, server, four runtime/network tests, 22 Morrowind integration tests and eight spec tests. Isolated client checks exercised the splash, title, Options twice, Load, pause and resume, and two host/disconnect cycles with matching world and character IDs. A standalone Morrowind server replicated the Balmora door and movement to two clients. The game profile still logs missing snow and blizzard meshes and an empty texture path.

### Gameplay UI

- [UIService](../apps/numidium/mwluav2/classes/services/uiservice.cpp) is available to application CLIENT scripts. The Morrowind scripts decide which dialogs to open, when to dismiss them and how to respond to input. Keep game window names and rules in Luau.
- Attach a visible root and call `UIService:CaptureInput(root, options)`. The top capture receives widget input. Closing a nested modal restores focus. Release the handle explicitly when closing. Hiding, detaching, disabling or destroying the subtree also ends the capture. Native windows can temporarily take over.
- `Pause = true` only pauses the private simulation. Hosted and remote servers continue to tick. Cursor mode during gameplay defaults to the player's UI preference. Locked hides the pointer and keeps gameplay controls suppressed.
- Tested Tab, Escape, nested focus, cleanup, private pause, the native pause menu and Save, title Options and Load, and two embedded host sessions. Inventory remains native. Consider a render-to-texture source for the character preview when migrating it.

### World objects and replication

- [Object](../components/luav2/object.cpp) is the base of the session hierarchy. Within one lifetime, repeated lookups return the same userdata. Removal leaves only Id, ClassName, IsValid and IsA available. A later object with the same ID gets a fresh handle.
- [WorldService, RecordService and PlayerService](../components/luav2/worldbindings.cpp) exist on both sides of a world session. Query the initial snapshot on CLIENT startup. Events describe subsequent changes. On private SERVER startup, wait for player admission before querying active cells. Use Player.Character for identity and Player.Actor for the controlled world object. Parent and GetChildren describe containment. RecordId identifies the shared base record. SERVER scripts with Morrowind.esm can use Numidium.Morrowind.GetGameSetting.
- [The native adapter](../apps/numidium/mwluav2/worldadapter.cpp) indexes active cells, placed references and registered inventory references. It leaves unresolved containers alone. Actors and doors refresh after simulation. Other references refresh on active cell or pointer registry changes. Loaded record summaries stay available for the rest of the session.
- SERVER can assign Door.IsOpen for eligible swinging doors. During activation decisions, writes are blocked so rejected commands cannot modify this state. SetAttribute accepts boolean, finite number, string or nil to remove. The default is private. Pass true as the third argument to replicate. Attributes last until the object's lifetime ends. Persistence is a separate decision.
- [Protocol 8](../components/network/worldprotocol.cpp) sends a full snapshot at admission, then changed objects and removals over reliable messages. CLIENT starts after SnapshotEnd. Remote characters use session IDs. Private play copies the same public state in process. Movement intent and activation requests stay distinct from state replication. No changes to the existing private or multiplayer save schemas.

## What ships today

[The base manifest](../files/data/builtin.nscripts) has 33 legacy entries. [The Morrowind build](../files/data-mw/CMakeLists.txt) appends [11 entries](../files/data-mw/builtin.nscripts.in). Count the combined 44 entries in `vfs-mw/builtin.nscripts` once. The four application entries live in `vfs/client.nscripts`. A single entry may run for many actors.

### Base game scripts

Paths are relative to [files/data/scripts/numidium](../files/data/scripts/numidium). The last column describes where the behavior should go. A split row requires tracing the messages across both sides.

| Current scope | Entry scripts | Behavior to preserve or review |
| --- | --- | --- |
| MENU, PLAYER | `mwui/init.lua` | Replace the remaining first-party use of legacy templates with v2 widgets. Retire unused template exports. |
| MENU, PLAYER, GLOBAL respectively | `settings/menu.lua`, `settings/player.lua`, `settings/global.lua` | CLIENT renders settings and saves preferences. SERVER controls gameplay settings. Identify permanent and save-specific keys before removing the Scripts tab bridge. |
| GLOBAL | `activationhandlers.lua`, `usehandlers.lua` | SERVER checks eligibility, runs rules and invokes the standard engine action exactly once when appropriate. Keep ESM4 door and book behavior separate from TES3. |
| GLOBAL | `worldeventhandlers.lua`, `crimes.lua` | SERVER controls time, pause, save flags, ownership and crime attribution. CLIENT presents effects. |
| GLOBAL and actor-local | `mechanics/globalcontroller.lua`, `mechanics/actorcontroller.lua` | SERVER changes item counts, condition, equipment, effects and stats. CLIENT plays positional sounds. |
| PLAYER | `mechanics/playercontroller.lua` | Separate automatic ESM4 doors from local messages. |
| PLAYER | `skillhandlers.lua` | SERVER dispatches skill use and level changes into the game rules below. |
| MENU | `camera/settings.lua`, `input/settings.lua` | CLIENT registers user settings and binding controls. Preserve existing values. |
| PLAYER | `input/playercontrols.lua`, `input/actionbindings.lua`, `input/smoothmovement.lua`, `input/gamepadcontrols.lua` | CLIENT samples actions, smooths input and handles menus. SERVER accepts allowed commands for the controlled actor. |
| PLAYER | `camera/camera.lua`, `ui.lua` | CLIENT camera, teleport resets, UI mode stack, native windows, HUD and messages. Separate input capture from pausing a world. |
| MENU | `cursors.lua` | Check v2 cursor coverage and remaining native consumers before retiring duplicate registration. |
| NPC, CREATURE | `ai.lua`, `music/actor.lua` | SERVER tracks AI packages and targets. Expose the relevant combat state to each listener for music. |
| Actor-local | `mechanics/animationcontroller.lua` | CLIENT blends animations. Identify text keys and completion signals that advance gameplay and give those a server simulation clock. |
| Actor-local and GLOBAL | `combat/interface_local.lua`, `combat/interface_global.lua` | Trace hit dispatch into the Morrowind rules. Several global functions are placeholders. |
| Actor-local and GLOBAL | `spellcasting/interface_local.lua`, `spellcasting/interface_global.lua`, `mechanics/projectiles.lua` | Trace application, explosion and impact dispatch into game rules. SERVER resolves the results. |
| MENU, PLAYER, GLOBAL, CUSTOM respectively | `console/menu.lua`, `console/player.lua`, `console/global.lua`, `console/local.lua` | Separate local diagnostics from authorized server administration. Retire cross-context code evaluation. |

### Additional Morrowind scripts

Paths are relative to [files/data-mw/scripts/numidium](../files/data-mw/scripts/numidium). Port each rule together with the corresponding base handler. Testing the base manifest alone would miss these implementations.

| Current scope | Entry scripts | Behavior to preserve or review |
| --- | --- | --- |
| GLOBAL | `cellhandlers.lua` | SERVER spawns leveled creatures on new exterior cells. Replace `world.players[1]` with an explicit level selection rule, including for an empty server. |
| GLOBAL, actor-local, PLAYER | `combat/global.lua`, `combat/local.lua`, `combat/settingspage.lua` | SERVER resolves armor, difficulty, wear, stagger and final hit application. CLIENT handles settings UI, sounds and visuals. |
| PLAYER | `playerskillhandlers.lua` | SERVER resolves progression, level changes and jail outcomes. Send prompts to the affected player. |
| GLOBAL, actor-local, DOOR/CONTAINER | `spellcasting/global.lua`, `spellcasting/local.lua`, `spellcasting/lockable.lua` | SERVER resolves area effects, hits, locks and crime. CLIENT renders glow and messages. Trace delayed effects. Replace `nearby.players[1]` with a validated instigator or an explicit environmental cause. |
| PLAYER, MENU | `music/music.lua`, `music/settings.lua` | CLIENT selects playlists and tracks using local preferences and relevant combat state. |
| PLAYER | `weather.lua` | Separate shared weather state from the local direction of storm visuals. Check whether direction affects simulation. |

### Other dependencies

- The 13 base helper modules cover camera, input, MWUI and settings. Morrowind adds `combat/common.lua`, `music/helpers.lua` and `spellcasting/common.lua`. Include [numidium_aux](../files/data/numidium_aux) and the Morrowind calendar configuration override in the dependency trace. Preserve useful algorithms. Retire unused helpers.
- Check [the Lua manager interface](../apps/numidium/mwbase/luamanager.hpp) in both directions. Include entry points with no bundled subscriber, native actions queued from scripts, calls from MWScript, timers, storage and object-local state. Trace additional manifests and scripts embedded in content separately from the bundled game.

## Gameplay baseline

The [menu](../scripts/data/morrowind_tests/menu.lua), [global](../scripts/data/morrowind_tests/global.lua) and [player](../scripts/data/morrowind_tests/player.lua) integration tests exercise the installed Morrowind master and combined built-ins. These are test probes for the existing behavior. Replace their legacy entry mechanisms when each feature moves. Keep the outcome checks.

| Path through the current engine | Observable result in the eight new gameplay tests |
| --- | --- |
| Plugin loading → content defaults → mod LOAD → store setup | Companion GMST, attribute and skill names, skill gain, effect names and ashstorm ID match the baseline. |
| `worldeventhandlers` → time manager | A pause tag freezes simulation time and releasing it resumes the world. |
| `objectActivated` → `activationhandlers` → `_runStandardActivationAction`. Inventory use or `UseItem` → `usehandlers` → `_runStandardUseAction` | An intercepted attempt leaves the ring in place. The next activation picks it up and use equips it. Both actions finish through the native queue. |
| `playercontrols` → actor controls read by `mwmechanics/actors.cpp` | Disabling movement clears forward and sideways input. |
| `mwclass/npc.cpp` skill use → `skillhandlers` → `playerskillhandlers` | Two half gains advance alchemy once, then progress resets. |
| NPC, creature or projectile hit → `Combat.onHit` → Morrowind handler → `Actor._onHit` → queued `HitAction` | A successful hit with modifiers and stagger disabled removes exactly two health points. |
| `mwmechanics/spellcasting.cpp` or reflection → `SpellCasting.applyMagicEffects` → `Actor.activeSpells:add` | Chameleon becomes active after the queued updates. Visual effects can be deferred further during pause. |
| `StateManager` → `LuaManager` and `LiveCellRef` → script save/load | An isolated test save restores a non-default third-person camera distance. |

The combat, skill and magic tests enter through the script interfaces to avoid random rolls. They do not simulate physical input or a full encounter. The game suite bypasses the title menu. Check the title, dialogs and pause menu separately in a graphical client.

### State to preserve

- `LuaManager::write/readRecord` handle global data. `LiveCellRef` calls `saveLocalScripts/loadLocalScripts` for object state. Preserve content remapping, local script attachments and pending saved timers during import.
- `camera/camera.lua` writes version 0 and `distance`. `input/playercontrols.lua` writes `sneaking`. `settings/common.lua` serializes non-permanent groups for player and global scripts. `console/local.lua` has a cleanup hook on load.
- Capture permanent settings separately, including `NumidiumInputBindings`, camera/controls groups, `SettingsNumidiumCombat`, `SettingsNumidiumMusic` and `NumidiumMusicPlaylistsTrackOrder`. Do not copy all of these to a character. Keep device preferences local.
- Account for `EnableObject` on ESM4 doors and `PlayOnHitEffects` for delayed magic effects. A restore should neither lose a pending game action nor replay an already committed effect.

## Two roles and their lifetimes

| Situation | CLIENT | SERVER |
| --- | --- | --- |
| Application startup and title | One application runtime, initially with only the services ready for use | No active world |
| Single-player | Same client plus a local player session | One local world, in process, no sockets required |
| Hosting | Same client, admitted like any other player | One local world accepting connections |
| Joining | Same client, connected to a remote world | Runs on the host |
| Dedicated server | None | One world that can run, pause and save with zero players |

- A role determines which services exist. A package determines what a script may do with them. Keep trusted application code separate from mod environments and session scripts. No server UI, rendering, physical input or local save dialogs. No client writes to authoritative state. Enforce this in native bindings, including retained handles.
- `SHARED` means reusable source loaded independently on each side. Never share module state, Lua references or C++ object pointers across roles. Support private modules within a role. Keep server-only source out of the required client distribution.
- Use lifecycle events and scoped subscriptions. Replace MENU with application events, GLOBAL with world events, PLAYER with local presentation and explicit server player/character events, and object-local scripts with filtered object events. LOAD becomes content preparation. No per-object VM. Release listeners, timers, handles and session module state when their scope ends.
- Give each VM a single execution thread at a time. Route input and presentation through CLIENT before rendering. Run bounded rule decisions at a defined server simulation phase before committing changes. Deliver notifications after commit. Ordinary signals cannot decide whether a pending action should run.
- Associate each command with the admitted player and controlled actor on the server. Validate sequence, world, target, permissions and game rules. A character belongs to an account, an actor can be controlled temporarily, and the server decides the outcome. Replicate only relevant committed state and private responses. A new subscriber needs an initial snapshot. In-process calls use the same checks and ordering as remote calls.

## How much v2 to build first

These are proposed additions. Settle the public names alongside the first scripts that use them.

| Existing API | First change | First consumer |
| --- | --- | --- |
| `RunService` | Make role available before connection. Keep client pre-render and server post-tick events separate. Add a server phase for decisions before a change commits. | Title startup and activation |
| `ContentService.HasFile` | Add a readiness signal with queryable state for late subscribers. Pass temporary record access only to trusted preparation code. | Game selection and Morrowind record defaults |
| `MultiplayerService` and `NetworkService` | Separate local world/session lifetime from network connection status. Expose world and character IDs only when assigned. Distinguish leaving a world from shutting down the client. | Private play, join, disconnect and rejoin |
| Existing UI, input and menu services | Register them directly on CLIENT when available. Deliver loading progress and completion independently of the legacy menu manager. | Loading screen, title and pause dialogs |
| No general v2 world binding yet | Start with scoped object IDs, read-only activation data, a validated request, a server decision and a committed outcome. | One door |

Keep service access consistent through `Numidium.Services` and use disconnectable signals for notifications. Describe role-specific availability accurately in the declarations. For example, the current `RunService` type requires `PreRender` even though the server lacks it. Defer a general replication API, arbitrary remote events and full record bindings until the ports show which operations need to be public.

## Implementation order

### 1. Capture behavior before changing execution

Start with repeatable single-player tests using the combined manifest. Extend the existing [Morrowind tests](../scripts/data/morrowind_tests) and use [legacy API tests](../scripts/data/integration_tests/test_lua_api) to find existing scenarios. For each feature record its native caller, script chain, final write, timing, saved data and observable result. Test without third-party Lua mods first.

Prioritize content initialization, title to new game, input, camera, pause, activation, item use, hits, spell effects, skill gain, saving and reloading. Keep representative old saves and settings as read-only fixtures. Record which actions require a default engine continuation and which only notify listeners. This is the first implementation batch. No behavior switches yet.

### 2. Make the runtime reusable

Use [the shared runtime](../components/luav2) independently of [network admission](../components/network/sessionscripts.cpp). Reuse [components/lua](../components/lua) and [the v2 bindings](../apps/numidium/mwluav2). Keep the existing Luau VM, watchdog, memory limits, protected calls, userdata, registry and serialization utilities. The legacy OpenMW scripting API already runs on Luau.

Unify service registration, signals, package identity, module loading and cleanup. Use the VFS and resolved content order for built-ins and mods. The current network loader skips the built-in manifest, accepts only SHARED imports and starts CLIENT after character assignment. Simply relabeling MENU will leave startup broken. Separate application entries from session entries within CLIENT. Keep content matching for peers, distinguish private server changes from required client resources, and handle saved fingerprints explicitly.

Pass when a client can boot without a connection, a server can run with no client, and role restrictions, module isolation, resource limits and repeated teardown are tested. Keep standalone single-player buildable without the networking target.

### 3. Move startup, content preparation and presentation

Boot CLIENT early in [engine.cpp](../apps/numidium/engine.cpp). Start trusted bootstrap code first. Expose content selection when the ordered list is known, BSA assets when the VFS is mounted, and drawing when the renderer and UI are ready. Start the loading view at the earliest point those prerequisites permit.

Preserve the [World::loadData ordering](../apps/numidium/mwworld/worldimp.cpp). Run deterministic first-party content preparation after file loading and before global initialization, store setup and validation. Give the preparation code narrow, temporary record builders. Freeze the result. Prepare once per content store, even when hosting. A dedicated server prepares its own store independently. A remote client cannot supply the server's records.

Move the four v2 entries, menus and loading UI off the legacy manager. Schedule progress updates on the client thread. Check for blocking loads, nested event pumps and VM re-entry before removing the separate [LoadingView](../apps/numidium/mwluav2/loadingview.cpp) VM. Keep the existing Scripts settings bridge until its dependents migrate.

Pass when cold startup, loading a save, title, options, pause, returning to title and reconnecting work without duplicate callbacks. Compare generated Morrowind records with the baseline. A dedicated server must prepare content without MyGUI.

### 4. Start the same server role for every world

Separate the simulation operations needed by scripts from the graphical engine. The current [WorldSession](../components/network/worldsession.cpp) demonstrates identities, doors and movement. It cannot yet run the full single-player simulation. Adapt the existing single-player world first. Extract the headless operations one feature at a time. Avoid running a second independent world beside the real one.

Create SERVER on new game or restore, before gameplay callbacks. Restore state before publishing readiness. Admit the local character through the same checks as other players. Use in-process command and snapshot queues for private play. On leave, invalidate the session, stop world work and release world state. Keep application UI alive. Opening a menu may pause private play. It must not pause other players by default.

Pass when a private game can start, save, reload and return to title without a network listener. Test zero players, two players, disconnect, reconnect and world replacement with stale handles.

### 5. Prove one complete gameplay path

Start with one ordinary unlocked TES3 door. Trace [player activation](../apps/numidium/mwworld/player.cpp), AI and MWScript through [the legacy handler](../files/data/scripts/numidium/activationhandlers.lua) to [the native action](../apps/numidium/mwlua/worldbindings.cpp). Use the existing multiplayer door test as a second test case.

1. CLIENT sends an activation request with a target ID. SERVER resolves the actor, target, distance, availability and pause state. AI and MWScript enter through trusted simulation calls.
2. A server Luau rule can reject, handle or request standard activation. Specify ordering and error behavior. Reject failed decisions without partial changes. Preserve existing effects such as breaking invisibility on standard activation.
3. Commit once. Replicate the door state to observers and send private feedback to the initiating player. Leave unrelated object types on the previous path during the port.

Pass when a local player and two loopback clients see the correct result, retries cannot toggle twice, invalid requests leave state unchanged, and a late joiner sees the current state. No legacy handler may also execute for a migrated action.

### 6. Establish the object hierarchy and replication model

See the checkpoint above. Use the new world services as the basis for the remaining systems.

### 7. Port the remaining systems in playable increments

| Order | Add to v2 as needed | Required check |
| --- | --- | --- |
| A | UI input capture, focus, native coexistence and private pause requests | Closing a dialog restores input. A multiplayer server keeps running. |
| Next | Client preferences, action sampling, camera and actor control requests | Input, gamepad, camera, HUD and menus still work. |
| B | Object and cell queries, timers, item use, inventory, equipment, effects, crime and remaining activation types | One item consumed once, correct actor charged, automatic doors and books covered separately. |
| C | World clock, spawns, actor lifecycle, AI, animation markers, weather and music | Empty server is valid. Two clients entering one cell cannot spawn it twice. Gameplay proceeds with no renderer. |
| D | Stats, skill progression, armor, hits, magic, projectiles, locks and presentation events | Compare controlled rolls, damage, wear, XP, spell impact and delayed effects. One server outcome regardless of client count. |
| E | Remaining settings, diagnostics and optional mod extension points with demonstrated consumers | First-party pages work without legacy script settings. No client can evaluate arbitrary server code. |

For each increment add tests, minimal native operations, corresponding declarations in [luau-spec/src](../luau-spec/src), and first-party v2 Luau rules. Keep game-specific rules under `numidium-v2/morrowind` and reusable engine operations game-neutral. Document role, readiness, mutability and replication for each addition. Port both sides of a dependency together. Remove the old route only after comparing results. Pull dependencies forward when necessary.

### 8. Handle saves throughout, then remove the legacy runtime paths

Begin save coverage in batch 1. Preserve SQLite snapshot data, content remapping and the distinction between world, account, character and local preferences. Check [state manager](../apps/numidium/mwstate/statemanagerimp.cpp) records, [cell references](../apps/numidium/mwworld/livecellref.cpp), script timers and permanent storage. Examples include saved sneak state, camera distance, non-permanent settings, custom bindings, music order and delayed callbacks.

Use [scoped persistence](../components/persistence) for new server state where appropriate. Require package and subject checks before exposing writes. Provide versioned import for required first-party data. Keep original saves intact. Detect unsupported legacy mod state before modifying a world and give an actionable error. Do not silently discard it or make single-player depend on a multiplayer save conversion.

Retiring the API breaks third-party scripts using legacy `numidium.*` packages and old context declarations. Report those scripts at content selection. Keep MWScript and data-only mod support distinct. Decide separately whether to provide an offline converter for particular legacy mods.

Delete obsolete registrations, containers, adapters, scripts, build entries and dependencies only after the combined manifest, native call sites, save readers and tests have replacements or explicit retirement decisions. Retain any readers needed for import. Verify there is no runtime dependency on legacy contexts, `engineHandlers`, legacy script settings or legacy Lua packages. Update repository guidance and legacy API documentation at cutover.

## Verification for implementation batches

Use the existing Visual Studio build. Run relevant gameplay and integration tests in addition to the network tests. Regenerate declarations and JSON for API changes.

```powershell
cmake --build --preset relwithdebinfo --target numidium numidium-server numidium-server-test numidium-persistence-test numidium-luav2-test
ctest --preset relwithdebinfo -R "^numidium-(server-|luav2-)" --output-on-failure
python scripts/integration_tests.py --numidium build/msvc2026-x64/RelWithDebInfo/numidium.exe --workdir build/msvc2026-x64/luav2-gameplay --data "$env:MORROWIND_DATA_DIR" scripts/data/morrowind_tests
npm --prefix luau-spec run build
npm --prefix luau-spec run check
```

Before final removal, exercise private play, embedded hosting, an empty dedicated server, two clients and late join, repeated return to title, old and new saves, and unsupported legacy content. Confirm all migrated rules run exactly once and client-only behavior never requires a server renderer.
