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

## Progress after batch 1

Phases 1–3 implemented. Resume with phase 4. The active-cell scan and startup quest discovery live in oblivion/obscript/lifecycle.lua. The C++ scheduler consumes per-instance intervals, pauses inactive owners and passes elapsed simulation time to handlers. The default quest interval is five seconds, overridden by fQuestDelayTime. Discovery begins with the first created character. Before moving it earlier, hook up the menu commands and test new game, late join and restore separately.

Quest stages, stage history and running/completion state use world pages. Journal history is per character in the current world. The menu still requests MQ01 stage 10 directly for each new character. Its message, conditions, substitution tokens and icon now come from the quest record. The opening temporarily ticks Charactergen every frame because the stage 5 delay assignment is bypassed. The stage 20 hold now applies to the managed encounter only.

The installed master has an extra EndIf in MGMageConversationFollowScript (0x6bdad). Its GameMode block is isolated on failure. Do not special-case this script. StartupQuest now runs and calls StopQuest, but AddTopic and Enable still need handlers. Recheck initialization in a fresh world once those are available.

## Baseline and removal checklist

- opening.lua and session.lua select ImperialDungeon01, CGPlayerStartMarker, MQ01 and Charactergen. The character creation UI currently starts from a missing name. Phase 4 owns the handoff.
- ValenDrethScript gates speech on tutorial completion and distance. Remove explicit 0x1fc43 movement to CGValenDrethTauntMarker in phase 6.
- Stage 13 substitutes distance from 0x1fc44 for trigger 0x97a3b. Stage 14 explicitly unlocks the gate. Replace in phases 5 and 7.
- opening.lua reserves the escort, reads speaker and convtimer, defers package results at 10 and 20 and limits packages at 13, 16 and 17. packages.lua looks ahead one stage. Replace in phase 6.
- Emperor 0x32a18 and Audience persistence are special cases for stage 17. Keep server revision checks and private dialogue state in phase 8.
- session.lua links 0x4e90d to 0x1fc41 for ten seconds and special-cases tunnel 0x248b2. Replace in phase 7.
- ui/opening.lua checks coordinates to announce arrival. CharGenQuest checks two marker distances for stage 22. Remove the checkpoint after combat events work.
- Outstanding commands include Autosave, DisablePlayerControls, EnablePlayerControls and SetEssential. Events include OnHit, OnDeath and OnStartCombat.

## Verification

Run numidium-luav2-test and numidium-esmloader-test with Oblivion.esm under ai-tests. Run scripts/test_oblivion_opening.py and scripts/test_oblivion_sessions.py with the installed Data directory. Verify all twenty Dreth branches, stair speech, approach, greeting, stale answer rejection, Baurus's passage line, shared travel and reload. Check Morrowind via scripts/test_inventory_ui.py --weapons. Use scripts/report_oblivion_conditions.py to inventory registered queries separately from scenario coverage.
