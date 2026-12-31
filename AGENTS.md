# Project Numidium

- `apps/numidium` contains the engine and game code. `apps` also contains the editor, launcher, tools, and tests. Shared code lives in `components`.
- Start with `components/lua` for the runtime and `apps/numidium/mwlua` for engine bindings. Replace LuaJIT and sol so Project Numidium uses only Luau.
- Preserve the functions, methods, and data in `files/lua_api` except where Luau requires a change. API cleanup, expansion, and multiplayer come later.
- Configure Visual Studio 2026 x64 with `cmake --preset msvc2026-x64`. Use `RelWithDebInfo|x64` in `build/msvc2026-x64/Numidium.slnx`, or run `cmake --build --preset relwithdebinfo` and `ctest --preset relwithdebinfo`. Keep build outputs disposable. Put dependency recipes in `extern` and local SDKs in `deps`.
- Follow `CODESTYLE.md`. Lua tests are in `apps/components_tests/lua` and `apps/numidium_tests/mwlua`.
- Always put AI test builds, temporary builds, scratch scripts, logs, profiles, and generated fixtures under `ai-tests/` at the repository root. Run standalone test executables from a subdirectory there so relative output stays contained. Keep permanent test sources in their normal test suites and use the existing CMake preset directory for the shared build.
- Read `files/data/scripts/numidium-v2/CODESTYLE.md` before working on Luau code.
- Use Lua API v2 in new dehardcoded Luau scripts. Ask for direction if a missing capability has no clear design for Lua API v2.
- Put AI-generated plans, notes, and documentation in `ai-notes/` unless the user specifies another location.
- Game functionality or mechanics that come from the original game's scripting engine (MWScript, OBScript, etc.) must be compiled/interpreted in C++ and bridged into Luau for function handling. Hardcoding sequences instead of allowing the game's scripting language to handle it via a Luau API bridge is not allowed.

## Luau API Spec
- Any changes to the Luau API spec in C must be reflected in the type declarations in `luau-spec/src`

## Ultimate Goal of the Repository and Project
- Overhaul Project Numidium to a new engine architecture focusing on client/server relationship with multiplayer support but a seamless and latency-free single-player experience that is in parity with the original OpenMW experience
- Complete removal of the previous Lua API (which is now Luau) in favor of the v2 API
- Complete removal of the previous LuaJIT and sol libraries in favor of Luau
- Segment all systems (engine and Luau) into game agnostic modules when they can be or game-specific modules when they must be (Morrowind, Oblivion, etc.)
	- This includes the UI as well - moved into Luau components (game agnostic) or specific game components
	- By the end of the project, all UI should only exist and be triggered from Luau scripts and components, with no hardcoded UI in the engine
- Support for multiple games (Morrowind, Oblivion, Skyrim, etc.) with a single engine and Luau API
- Use Project Numidium for the product, `Numidium` for the Luau global and `numidium` for modules, targets and filenames. Use .ngame, .naddon, .nscripts, .nfx and .nfont for content. Save worlds and characters in SQLite.