# OpenMW-Nox

- `apps/openmw` contains the engine and game code. `apps` also contains the editor, launcher, tools, and tests. Shared code lives in `components`.
- Start with `components/lua` for the runtime and `apps/openmw/mwlua` for engine bindings. Replace LuaJIT and sol so OpenMW uses only Luau.
- Preserve the functions, methods, and data in `files/lua_api` except where Luau requires a change. API cleanup, expansion, and multiplayer come later.
- Use `RelWithDebInfo|x64` in `MSVC2026_64/OpenMW.slnx`. From the shell, run `cmake --build MSVC2026_64 --config RelWithDebInfo --target openmw` to reuse the Visual Studio 2026 build outputs. Make project changes in CMake.
- Follow `CODESTYLE.md`. Lua tests are in `apps/components_tests/lua` and `apps/openmw_tests/mwlua`.
- Read `files/data/scripts/omw-v2/CODESTYLE.md` before working on Luau code.
- Use Lua API v2 in new dehardcoded Luau scripts. Ask for direction if a missing capability has no clear design for Lua API v2.
- Put AI-generated plans, notes, and documentation in `ai-notes/` unless the user specifies another location.

## Luau API Spec
- Any changes to the Luau API spec in C must be reflected in the type declarations in `luau-spec/src`

## Ultimate Goal of the Repository and Project
- Overhaul OpenMW to a new engine architecture focusing on client/server relationship with multiplayer support but a seamless and latency-free single-playe experience that is in parity with the original OpenMW experience
- Complete removal of the previous Lua API (which is now Luau) in favor of the v2 API
- Complete removal of the previous LuaJIT and sol libraries in favor of Luau
- Segment all systems (engine and Luau) into game agnostic modules when they can be or game-specific modules when they must be (Morrowind, Oblivion, etc.)	
	- This includes the UI as well - moved into Luau components (game agnostic) or specific game components
	- By the end of the project, all UI should only exist and be triggered from Luau scripts and components, with no hardcoded UI in the engine
- Support for multiple games (Morrowind, Oblivion, Skyrim, etc.) with a single engine and Luau API
- Eventually renamed separate from OpenMW - a new name for the engine and project will be chosen when the project is ready to be released as a standalone product