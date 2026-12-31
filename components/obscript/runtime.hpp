#pragma once

struct lua_State;

namespace OBScript
{
    // Only command registration is public. Execution stays inside the server scenario.
    void registerService(lua_State* lua);
    void pushContext(lua_State* lua);
    void pushDecoder(lua_State* lua);
}
