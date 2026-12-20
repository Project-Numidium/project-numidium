#include "content.hpp"
#include "world.hpp"

#include <luav2/contentdefaults.hpp>

#include <components/esm3/loadgmst.hpp>
#include <components/esm3/loadmgef.hpp>
#include <components/fallback/fallback.hpp>
#include <components/lua/binding.hpp>
#include <components/lua/mathbindings.hpp>
#include <components/misc/strings/lower.hpp>

namespace LuaV2
{
    using namespace LuaUtil::Binding;

    void pushMathValues(lua_State* lua)
    {
        constexpr const char* key = "Numidium.MathValues";
        if (lua_getfield(lua, LUA_REGISTRYINDEX, key) != LUA_TNIL)
            return;
        lua_pop(lua, 1);
        LuaUtil::pushMathPackage(lua);
        lua_pushvalue(lua, -1);
        lua_setfield(lua, LUA_REGISTRYINDEX, key);
    }

    void addGameSetting(World& world, const ESM::GameSetting& setting)
    {
        const auto key = Misc::StringUtils::lowerCase(setting.mId.getRefIdString());
        const auto& value = setting.mValue;
        switch (value.getType())
        {
            case ESM::VT_String:
                world.mGameSettings[key] = value.getString();
                break;
            case ESM::VT_Int:
                world.mGameSettings[key] = static_cast<double>(value.getInteger());
                break;
            case ESM::VT_Float:
                world.mGameSettings[key] = static_cast<double>(value.getFloat());
                break;
            default:
                break;
        }
    }

    void addGameSetting(lua_State* lua, const ESM::GameSetting& setting)
    {
        const auto& value = setting.mValue;
        switch (value.getType())
        {
            case ESM::VT_None:
                lua_pushliteral(lua, "");
                break;
            case ESM::VT_String:
                pushString(lua, value.getString());
                break;
            case ESM::VT_Int:
                lua_pushinteger(lua, value.getInteger());
                break;
            default:
                lua_pushnumber(lua, value.getFloat());
                break;
        }
        lua_setfield(lua, -2, Misc::StringUtils::lowerCase(setting.mId.getRefIdString()).c_str());
    }

    void prepareTes3Content(lua_State* lua)
    {
        lua_setreadonly(lua, -1, true);
        loadText(lua, sContentDefaults, "morrowind/content_defaults.lua");
        call(lua, 0, 1);
        lua_insert(lua, -2);

        lua_newtable(lua);
        for (const auto& [key, value] : Fallback::Map::getIntFallbackMap())
        {
            lua_pushinteger(lua, value);
            lua_setfield(lua, -2, key.c_str());
        }
        for (const auto& [key, value] : Fallback::Map::getFloatFallbackMap())
        {
            lua_pushnumber(lua, value);
            lua_setfield(lua, -2, key.c_str());
        }
        for (const auto& [key, value] : Fallback::Map::getNonNumericFallbackMap())
        {
            pushString(lua, value);
            lua_setfield(lua, -2, key.c_str());
        }
        lua_setreadonly(lua, -1, true);

        lua_newtable(lua);
        for (int i = 0; i < ESM::MagicEffect::Length; ++i)
        {
            const auto effect = ESM::MagicEffect::indexToRefId(i);
            pushString(lua, ESM::MagicEffect::refIdToGmstString(effect));
            lua_setfield(lua, -2, effect.getRefIdString().c_str());
        }
        lua_setreadonly(lua, -1, true);
        pushMathValues(lua);
        call(lua, 4, 1);
        lua_pushvalue(lua, -1);
        lua_setfield(lua, LUA_REGISTRYINDEX, "Numidium.Tes3Defaults");
    }
}
