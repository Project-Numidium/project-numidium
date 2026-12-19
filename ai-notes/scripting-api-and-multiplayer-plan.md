# Project Numidium Lua API v2 and multiplayer plan

Keep the Project Numidium API available through its existing imports and script declarations. Give Lua API v2 explicit opt-in, execution phases, and authority. Have both APIs call the same engine operations. Preserve the Project Numidium behavior in single-player and qualify multiplayer support mod by mod.

## API and documentation

| Approach | Consequence |
| --- | --- |
| Replace `numidium.*` and the published reference | Existing mods lose their import names and behavioral reference. A legacy directory alone cannot preserve runtime behavior. |
| Implement the new API entirely by composing `numidium.*` calls | Suitable for convenience helpers. Mechanics that need different timing, atomic changes, or server authority inherit the old API's limits. |
| Keep two public APIs over shared engine operations | Preserves established imports while letting v2 define new timing, capabilities, and data types. Requires explicit compatibility tests and some adapters. |

Keep `files/lua_api` and publish **Project Numidium compatibility** and **Lua API v2** as two navigable references. Use v2 for new examples, and keep links to Project Numidium packages, auxiliary libraries, built-in script interfaces, and events stable. A source directory move is a documentation build decision. The current generator reads `files/lua_api/numidium/*lua` and also extracts interface docs from bundled scripts. [API spec](../files/lua_api) · [Documentation generator](../docs/source/generate_luadoc.sh)

Service names such as `Numidium.Services.SimulationService` are illustrative names. Decide the actual surface from the first working mechanic. Keep `core.API_REVISION` for the Project Numidium surface and give v2 separate major-version and capability information. Select v2 and its entry points explicitly in mod metadata, per mod. Existing `.nscripts` and ESM declarations continue to select the Project Numidium path automatically. Let a mod ship both profiles where useful. Keep shared imports such as math and pure helpers simple. Design each translation at the boundary where it is needed, and keep compatibility behavior out of generic engine operations. [API revision](../CMakeLists.txt:82) · [Project Numidium package and interface reference](https://openmw.readthedocs.io/en/stable/reference/lua-scripting/api.html)

```mermaid
flowchart TD
    Legacy["Existing mods · numidium.*"] --> Compat["Project Numidium bindings and compatibility adapters"]
    V2["Lua API v2 mods"] --> New["V2 bindings by role and phase"]
    Compat --> Operations["Shared engine queries and validated operations"]
    New --> Operations
    Operations --> Simulation["Authoritative simulation"]
    Operations --> Presentation["Client presentation"]
```

Treat compatibility as a behavior to verify. Record package availability by context, function signatures and return values, userdata identity and access checks, event ordering, built-in interface versions, timer behavior, and save and storage layouts. Retain the existing save representation and script identities for existing mods. Give new persistent state its own versioned schema. Access to existing data stays behind the compatibility view or an explicit migration.

## Frame timing and dehardcoding

The renderer overlaps with the ordinary Lua worker update. The engine applies that update's queued world changes in the next frame's synchronized update. The synchronized phase already runs menu and player input and `onFrame` handlers before applying delayed actions. Preserve this ordering for Project Numidium entry points. A new package can reach a different phase only through an explicit engine entry point. [Engine frame order](../apps/numidium/engine.cpp:466) · [Worker and rendering](../apps/numidium/engine.cpp:591) · [Synchronized handlers](../apps/numidium/mwlua/luamanagerimp.cpp:363)

| Execution phase | Intended use |
| --- | --- |
| Client input and presentation | Capture input before local simulation or send it to the server. Update UI, camera, audio, and visual effects before the relevant presentation step. Keep reads and writes within the capabilities of that client. |
| Authoritative decision before commit | Run a small set of named hooks at the point where simulation needs the result. A hook inspects the relevant state and returns a decision or typed intent. The engine validates and applies it in the same simulation step if permitted. |
| Post-commit events and background work | Observe committed outcomes, dispatch notifications, and queue future changes. Document when those changes become visible and when a requester gets the outcome. |
| Content load | Allow record transforms before a world starts, with deterministic load order and validation. For multiplayer, the server controls gameplay content and clients verify the required mod and content versions. |

Give pre-commit hooks a limited query surface, an execution budget, a defined failure policy, and deterministic handler order. Keep them non-yielding and disallow I/O, recursive simulation entry, and arbitrary world mutations during the decision. Build and validate the operation in C++ before committing it. A script error can discard its pending operation. Script-private state already changed by the hook needs its own recovery behavior where it matters.

Keep physics stepping, object lifetime, action validation, synchronization, and network replication in the engine. Move tunable policies, decisions, quest logic, and presentation to Luau where their inputs and effects can be described. For each mechanic pick one of three routes. Use the existing asynchronous interface when its latency is fine. Add a bounded simulation hook when an engine decision needs the answer in the current step. Keep the mechanic native where a hook would expose too much live state or run in a hot inner loop.

Use a single implementation of each committed operation. During conversion, keep the old native route selectable while comparing outcomes, then have both entry points use the shared operation. Keep the old callback at its existing point in the lifecycle. If an old callback can suppress default behavior, document where that veto still participates. Select a compatibility profile when new timing or authority changes a mechanic enough that its old interception semantics cannot coexist. Avoid calling both old and new defaults for one action.

## Multiplayer execution

Model role and phase separately. Use the same authoritative operations in single-player and multiplayer. First prove the shared path in the existing local process. Introduce explicit client/server separation for the first networked mechanic, with separate VM states in a listen-server process. A dedicated server will also need a headless engine boundary for world and simulation dependencies. Registry references and userdata belong to the VM that created them. Send IDs or serializable values and resolve them on the receiving side. Luau's embedding guidance recommends separate VMs where isolation matters. [Luau sandbox environments](https://luau.org/sandbox/#environment)

| Role | Runs | Crosses the network |
| --- | --- | --- |
| Authoritative server | Gameplay, world mutations, NPC decisions, validation, and gameplay persistence | Validated state deltas, acknowledged outcomes, and explicit events to interested clients |
| Owning client | Input, UI, camera, audio, local preferences, and presentation for the player | Declared requests such as activation or movement intent |
| Other clients | Presentation for replicated actors and state they are allowed to observe | Server-provided state and events within their visibility scope |
| Shared modules | Pure helpers and agreed payload definitions loaded in the appropriate environments | Values encoded by a declared schema |

Define replication per message or state component. Identify the permitted sender, recipients, payload shape, sequencing and reliability requirements, and reconnect behavior. The server resolves object IDs and validates each request against current state. A same-tick decision applies on the server. The client receives the committed result later, according to network latency and replication scheduling. Keep optional client prediction reversible and reconcile it with the server result. Replicate durable gameplay state separately from transient effects. Send an initial snapshot on join or resync and apply subsequent deltas in order where needed. Keep `sendEvent`, storage sections, and built-in interfaces local to their existing profile unless an explicit bridge defines serialization, routing, and permissions. Separate a client preference from a server-owned setting even when both have the same display name.

The existing contexts are a starting point for assessing old mods, since `GLOBAL`, object-local, player, menu, and load roles already have different packages. They do not fully specify multiplayer placement. Global gameplay is a server candidate after checking single-player assumptions such as `world.players[1]`. Player and menu UI or input are client candidates. Object-local code may mix gameplay decisions with animation, sound, or effects, so review its entry points before choosing a side. Content scripts that change records need a server-selected load order and compatible client content. [Existing context types](../apps/numidium/mwlua/context.hpp:16) · [Built-in script declarations](../files/data/builtin.nscripts)

Offer distinct support claims: **Numidium-compatible in single-player**, **tested with the multiplayer compatibility profile**, and **multiplayer with Lua API v2**. Start multiplayer with explicitly enabled mods and an agreed version set. Give mod authors actionable findings such as a missing client capability, a server request that needs an explicit handler, or a single-player assumption. Track support by mod and version for the modes actually tested.

## Implementation order and exit criteria

1. **Protect existing mods.** Pin the compatibility reference to the Project Numidium revision carried by the fork and inventory built-in interfaces as well as `numidium.*`. Baseline observable timing, action order, context permissions, save and storage behavior, and load order. Assemble a versioned corpus across UI, settings, camera, object-local and global gameplay, and load scripts. Include Hit and Miss Indicators and TakeCover from the migration checks. Measure the tested corpus and disclose its coverage before making a claim about the majority of mods. Check Luau source acceptance separately from API behavior.
2. **Characterize one timing-sensitive action end to end.** Instrument one activation request across input, Lua dispatch, queueing, simulation commit, and presentation. Use `I.Activation` as a compatibility fixture and choose one bounded standard action after tracing it. The existing Lua activation script already decides whether to call `world._runStandardActivationAction`, which queues the native action. This makes it a useful test of scheduling and preservation of existing handlers. Record the current action order and save effects before changing anything. [Activation interface](../files/data/scripts/numidium/activationhandlers.lua:38) · [Native activation binding](../apps/numidium/mwlua/worldbindings.cpp:263)
3. **Add the first opt-in v2 hook.** Extract one validated native operation and let the selected Luau hook return a decision for it. Run the v2 hook within the simulation phase that needs the answer and keep the legacy path at its original phase. Test the old handler chain and cancellation behavior, the new commit phase, invalid intents, error and timeout handling, and visibility of committed results. Run the compatibility corpus and existing RelWithDebInfo tests with both APIs installed. Compare outcomes before deciding which additional mechanics to move.
4. **Use that action for a two-client multiplayer slice.** One client sends intent, the server validates and commits once, and both clients see the appropriate result. Test contention between two clients, duplicate requests, late join or reconnect, a rejected request, and presentation that must stay private to one client. Then exercise the same action through the in-process single-player path. Use observable behavior and source dependency checks to guide what needs to be separated for a headless server.
5. **Expand mechanic by mechanic.** Publish the v2 reference with its timing and authority tables as the new surface stabilizes. Report corpus results, distinguish errors in Luau source from behavioral regressions, and retain old saves in the test fixtures. Deprecate individual compatibility features only with a documented replacement, notice, and evidence about affected mods.

The first implementation milestone is one old mod running unchanged alongside one opt-in v2 mechanic that resolves at a defined simulation point. Expand the API once that combination passes.
