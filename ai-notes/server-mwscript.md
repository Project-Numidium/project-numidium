# Server MWScript

The session server reads TES3 source records in content order. A local Morrowind.esm inventory found 632 named scripts and 12,799 INFO entries with result text, including comments. The engine compiles source on demand. Arithmetic, branches, locals and loops use the existing interpreter. Each invocation has a 20,000 instruction limit. The client receives replicated changes, private prompts and audio instructions.

## Where to work

- `components/esmloader/interiordoor.cpp` collects declarations and attachments and selects INFO responses.
- `components/mwscript` compiles scripts, schedules them, stores variables and connects extension instructions to the server VM. Command arguments and function return types come from the compiler. A missing operation stops that script instance and logs the name. Earlier effects in a failing script can remain.
- `files/data/scripts/numidium-v2/morrowind/mwscript` registers Morrowind handlers and scope choices. SERVER modules can override a registered opcode before world entry. A handler must finish synchronously. Save IDs or values for later use instead of keeping the invocation context.
- `luau-spec/src/classes/services/MWScriptService.d.luau` and `luau-spec/src/classes/MWScriptContext.d.luau` document the bindings.
- `files/data/scripts/numidium-v2/morrowind/ui/dialogue.lua` presents prompts. Responses supply the current revision, an option index and optional character name. The connection determines the player.

## State and testing

Global variables default to world scope. Attached scripts key locals by reference. Character and CharacterObject state lives with the character. Session state expires with the server. Shared multiplayer ticks have no implicit player. Activations, choices and dialogue supply their initiating player. New Game without a start override uses the original Main and CharGen scripts. Explicit start cells, skip-menu and hosted worlds keep the configured spawn.

Run `numidium-server-test.exe --chargen "<Morrowind Data Files directory>"` with Morrowind.esm and Morrowind.bsa. This opt-in integration check runs headless. It checks that the HUD starts locked, answers prompts and follows the guard by repositioning the player along his route. The guard navigates the lower deck and stairs under simulation. The test moves the player up the hatch steps, activates the hatch, checks for the exterior guard, then uses server travel to reach the dock, Census Office, papers, captain and exit. It checks the menu unlocks on release. It does not walk the player through every intermediate door or test manual mouse input. The normal server-world CTest includes a two-character script isolation fixture. The network UI test in `scripts/test_inventory_ui.py` checks the opening and a save/reload with inventory pinning enabled.

Client visibility needs to run even when server sessions pause native mechanics. A cell can load while the player is still at the old location, so the initial processing-range check alone can hide newly loaded NPCs until the next cell change.

NPC walking uses the loaded movement settings, Speed and encumbrance. Before resolving an inventory, only fixed items contribute to its initial weight. Leveled loot and NPCs with auto-calculated stats still need parity checks. The escort can pause when the player falls behind and resume at a closer distance.

The original mechanics code and SERVER share pathgrid search, route following, steering and obstacle recovery in `components/navigation`. SERVER loads TES3 pathgrids in plugin order and builds Detour tiles on demand from streamed collision geometry. Luau chooses destinations. Run `numidium-server-test --chargen "<Morrowind Data Files directory>"` to check the ship guard, hatch and Census Office with real content.

## Remaining compatibility work

- Revisit [first visits with existing characters](multiplayer-persistence.md#first-visit-with-an-existing-character) when moving character generation and introductory quest logic into SERVER Luau.
- Compare movement timing and long detours against native Numidium. Server tile construction is synchronous and limited to the route vicinity. Check flying, swimming, crowd avoidance, exterior actor bounds and AI package scheduling separately.
- Expand coverage beyond the initial opcode set. Identify gaps from SERVER MWScript diagnostics. Decorative sign rotation, some sound effects, full AI packages, factions, crime, magic, cinematics and complex dialogue filters need additional work.
- Supported dialogue comparisons cover local variables, globals, item counts and journal indices. Add missing predicates and result commands together. Result compilation rejects unknown operations before executing rewards. Full transactional rollback on a handler error is still outstanding.
- Race, class and birthsign selection uses content records. Full stat derivation, appearance editing, custom classes and native character creation presentation need separate work.
- Review player-relative scripts from each mod. Choosing a character scope does not make a shared NPC or door private. Unrecognized multiplayer scripts must never silently select the first connected player.
- Keep checking activation, equipment and transfer events on scripted items. Inventory script execution and simulation in neighboring streamed cells still differ from native Numidium.
