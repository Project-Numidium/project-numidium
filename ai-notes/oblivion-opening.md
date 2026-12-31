# Oblivion opening migration

Keep SCDA decoding, execution, event dispatch and tick scheduling in C++. TES4 command semantics, quest rules and presentation belong to server or client Luau v2 as appropriate. The master and plugins own encounter content. Preserve per-character journals, shared world state and Morrowind isolation.

## Batches

1. Inventory hardcoded dependencies and lock down the real opening with stage and package regressions.
2. Discover, attach, schedule and retire scripts on active placements and quests.
3. Implement startup, start, stop, delays, stages, conditional journal entries, history and completion.
4. Implement character generation and menu commands. Replace manual creation and tutorial initiation with CharGenQuest stage 5, MQ01Script and MQ01 stages 5 and 10.
5. Generate OnTrigger and activation events from actual volumes and interacting references.
6. Complete travel, follow, escort, waiting and activation procedures, navigation and package completion. Remove Rendezvous and encounter scheduling overrides.
7. Handle doors through AI and discover NIF sequences for PlayGroup. Remove switch, wall and scripted travel exceptions.
8. Generalize forced conversations, listener persistence, speech timing and package continuation.
9. Implement essential state, combat events and ambush commands.
10. Delete the opening director, hardcoded prompts, travel shortcuts and stage limits.
11. Verify stage 22 and beyond, save restoration, multiplayer and plugin overrides.

## Progress after batch 4

Phases 1–11 implemented for the opening through the first ambush. Keep the installed-master regressions below when changing package timing.

- Phases 1–3. The active-cell scan and startup quest discovery live in oblivion/obscript/lifecycle.lua. The C++ scheduler tracks owner intervals and elapsed simulation time. Quest stages and history use world pages. Journals are per character.
- Phase 4. The session supplies the initial quest form to Lifecycle:BeginCharacter. Its GameMode and stage 5 result drive creation. MQ01Script advances the tutorial through stages 5 and 10 after the menu closes. Late joiners use their own creation state and receive achieved journal entries without rewinding the world. MenuMode supports numeric filters and the race menu. Other menu IDs and general message box answers still need integration.
- Phase 5. Server scripts query separate nonblocking NIF sensor geometry via SimulationService:GetActorsInTrigger. Lifecycle dispatches OnTrigger for overlapping actors and OnActivate with the interacting reference. Exercise the real stage 13 trigger by walking into it.
- Phase 6. packages.lua evaluates current package conditions, navigates to markers or actors, follows moving targets, waits for followers and dispatches activation and completion. Shared speech timers defer arrival during exchanges. Dreth and the escort use their package lists.
- Phase 7. Packages probe doors, check ownership and keys, and dispatch OnActivate. XTEL supports local package shortcuts within the current cell. Player travel uses standard portals after script approval. Activator Forward and Backward clips use NIF durations and text keys. No stage override, switch/wall pair or tunnel permission flag is needed.
- Phase 8. Dialogue packages and StartConversation use the speaker and listener. Save INFO and package identity per character and speaker, check response revisions, and finish the package after the final response. Only the intended listener can acknowledge timed speech.
- Phase 9. Server Luau applies essential overrides, faction reactions and NPC melee damage. OBScript receives OnStartCombat, OnHit and OnDeath. The installed master triggers the ambush at stage 22 and advances to 26. The player airborne-time damage estimate excludes placed NPCs so package drops do not kill them before combat. NPC fall damage, full damage formulas, player fighting, combat animations and general routing between cells remain separate work.
- Phase 10. simulation.lua coordinates character profiles, activation, conversation and simulation ticks. obscript/navigation.lua handles package movement. The interaction UI displays authored speech without checking a cell, stage or coordinates. Door and activator audio use record sounds and animation events. The UI and server use Oblivion.Interaction. Both ends must be updated together.
- Phase 11. The installed-master integration test saves with active combat targets and advances both worlds to stage 26. It checks the four assassins and Renault, the closed passage, per-character dialogue history and late-join journals. A generated plugin replaces the start marker transform, renames the initial quest and runs replacement SCDA that selects stage 42. The live UI test installs its own stage observer beside an isolated executable. Production clients do not receive an opening stage mirror.

## Boundaries and follow-up

- Oblivion session defaults still identify the stock starting cell, marker, player base and initial quest. Charactergen lacks the Start Game Enabled flag. The quest form resolves through load order, and the selected cell must contain a valid start marker. New characters still need a private identity menu if the script did not request one.
- OBJournal stores reached journal stages in order. Older saves use authored order for the stages in OBStageHistory. Each listener evaluates their own conditions. Catch-up never executes result fragments.
- The installed master has an extra EndIf in MGMageConversationFollowScript (0x6bdad). Keep failures isolated. Check unresolved GetDistance queries for dormant references. The exit script requests a MessageBox for a locked door, which still needs string and button handling. Verify later encounters separately before claiming full tutorial coverage.

## Verification

Run numidium-luav2-test and numidium-esmloader-test with Oblivion.esm under ai-tests. Run scripts/test_oblivion_opening.py and scripts/test_oblivion_sessions.py with the installed Data directory. Verify all twenty Dreth branches, stair speech, approach, greeting, stale answer rejection, Baurus's passage line, shared travel and reload. Check Morrowind via scripts/test_inventory_ui.py --weapons. Use scripts/report_oblivion_conditions.py to inventory registered queries separately from scenario coverage.
