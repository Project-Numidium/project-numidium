#ifndef NUMIDIUM_COMPONENTS_LUAV2_CONTENT_HPP
#define NUMIDIUM_COMPONENTS_LUAV2_CONTENT_HPP

struct lua_State;

namespace ESM
{
    struct GameSetting;
}

namespace LuaV2
{
    class World;
    void addGameSetting(World& world, const ESM::GameSetting& setting);
    // Populate a private table with the effective settings in plugin order.
    void addGameSetting(lua_State* lua, const ESM::GameSetting& setting);
    // Replace that table with the frozen TES3 drafts. No live store is exposed to scripts.
    void prepareTes3Content(lua_State* lua);
    void pushMathValues(lua_State* lua);
}

#endif
