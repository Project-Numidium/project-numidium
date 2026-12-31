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

## Progress after batch 3

Phases 1–9 implemented for the opening. Resume with phase 10. Keep the installed-master regressions below when changing package timing.

- Phases 1–3. The active-cell scan and startup quest discovery live in oblivion/obscript/lifecycle.lua. The C++ scheduler tracks owner intervals and elapsed simulation time. Quest stages and history use world pages. Journals are per character.
- Phase 4. opening.lua still boots Charactergen for a new world. Its GameMode and stage 5 result drive creation. MQ01Script advances the tutorial through stages 5 and 10 after the menu closes. Late joiners use their own creation state and receive achieved journal entries without rewinding the world. MenuMode supports numeric filters and the race menu. Other menu IDs and general message box answers still need integration.
- Phase 5. Server scripts query separate nonblocking NIF sensor geometry via SimulationService:GetActorsInTrigger. Lifecycle dispatches OnTrigger for overlapping actors and OnActivate with the interacting reference. Exercise the real stage 13 trigger by walking into it.
- Phase 6. packages.lua evaluates current package conditions, navigates to markers or actors, follows moving targets, waits for followers and dispatches activation and completion. Shared speech timers defer arrival during exchanges. Dreth and the escort use their package lists.
- Phase 7. Packages probe doors, check ownership and keys, and dispatch OnActivate. XTEL supports local package shortcuts within the current cell. Player travel uses standard portals after script approval. Activator Forward and Backward clips use NIF durations and text keys. No stage override, switch/wall pair or tunnel permission flag is needed.
- Phase 8. Dialogue packages and StartConversation use the speaker and listener. Save INFO and package identity per character and speaker, check response revisions, and finish the package after the final response. Only the intended listener can acknowledge timed speech.
- Phase 9. Server Luau applies essential overrides, faction reactions and NPC melee damage. OBScript receives OnStartCombat, OnHit and OnDeath. The installed master triggers the ambush at stage 22 and advances to 26. The player airborne-time damage estimate excludes placed NPCs so package drops do not kill them before combat. NPC fall damage, full damage formulas, player fighting, combat animations and general routing between cells remain separate work.

The installed master has an extra EndIf in MGMageConversationFollowScript (0x6bdad). Keep failures isolated. Check unresolved GetDistance queries for dormant references and revisit StartupQuest when AddTopic and Enable are available.

## Remaining removal checklist

- opening.lua and session.lua still select ImperialDungeon01, CGPlayerStartMarker, MQ01 and Charactergen. Remove the remaining startup assumptions in phase 10.
- ui/opening.lua still uses a coordinate prompt. Remove it with the opening director. Leave the authored marker checks in CharGenQuest.
- Verify continuation after restoring mid-ambush and test plugin changes to the encounter in phase 11.

## Verification

Run numidium-luav2-test and numidium-esmloader-test with Oblivion.esm under ai-tests. Run scripts/test_oblivion_opening.py and scripts/test_oblivion_sessions.py with the installed Data directory. Verify all twenty Dreth branches, stair speech, approach, greeting, stale answer rejection, Baurus's passage line, shared travel and reload. Check Morrowind via scripts/test_inventory_ui.py --weapons. Use scripts/report_oblivion_conditions.py to inventory registered queries separately from scenario coverage.
