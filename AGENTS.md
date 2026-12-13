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