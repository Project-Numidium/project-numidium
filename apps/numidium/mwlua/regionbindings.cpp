#include "regionbindings.hpp"

#include <algorithm>
#include <limits>

#include <components/esm3/loadregn.hpp>
#include <components/lua/readonly.hpp>
#include <components/lua/sharedvalues.hpp>

#include "../mwworld/weather.hpp"

#include "recordstore.hpp"

namespace MWLua
{
    namespace
    {
        constexpr char regionType[] = "ESM3_Region";
        constexpr char soundRefType[] = "ESM3_RegionSoundRef";

        void pushSoundRef(lua_State* lua, const ESM::Region::SoundRef& record)
        {
            using namespace LuaUtil::Binding;
            if (luaL_newmetatable(lua, soundRefType))
            {
                setFunction<+[](lua_State* state) -> int {
                    const auto& ref
                        = *static_cast<const ESM::Region::SoundRef*>(luaL_checkudata(state, 1, soundRefType));
                    pushString(state, "ESM3_RegionSoundRef[" + ref.mSound.toDebugString() + "]");
                    return 1;
                }>(lua, "__tostring");
                setFunction<+[](lua_State* state) -> int {
                    const auto& ref
                        = *static_cast<const ESM::Region::SoundRef*>(luaL_checkudata(state, 1, soundRefType));
                    const auto key = checkString(state, 2);
                    if (key == "soundId")
                        pushString(state, ref.mSound.serializeText());
                    else if (key == "chance")
                        lua_pushinteger(state, ref.mChance);
                    else
                        lua_pushnil(state);
                    return 1;
                }>(lua, "__index");
            }
            lua_pop(lua, 1);
            pushUserdata(lua, soundRefType, record);
        }

        int rejectWeatherMutation(lua_State*)
        {
            throw std::runtime_error("Regional weather is controlled by the SERVER WeatherService");
        }

        void pushWeatherProbabilities(lua_State* lua, const ESM::Region& region)
        {
            lua_newtable(lua);
            const auto& world = *MWBase::Environment::get().getWorld();
            const auto& chances = region.mData.mProbabilities;
            for (const auto* weather : world.getAllWeather())
            {
                const auto found = chances.find(weather->mId);
                LuaUtil::pushRefId(lua, weather->mId);
                lua_pushinteger(lua, found == chances.end() ? 0 : found->second);
                lua_rawset(lua, -3);
            }
            LuaUtil::wrapReadOnly(lua);
        }
    }

    template <>
    void pushRecord(lua_State* lua, const ESM::Region* record)
    {
        using namespace LuaUtil::Binding;
        if (!record)
        {
            lua_pushnil(lua);
            return;
        }
        if (luaL_newmetatable(lua, regionType))
        {
            setFunction<+[](lua_State* state) -> int {
                const auto& region = checkRecord<ESM::Region>(state, regionType);
                pushString(state, "ESM3_Region[" + region.mId.toDebugString() + "]");
                return 1;
            }>(lua, "__tostring");
            lua_createtable(lua, 0, 2);
            setFunction<rejectWeatherMutation>(lua, "setProbability");
            setFunction<rejectWeatherMutation>(lua, "resetProbability");
            setFunction<+[](lua_State* state) -> int {
                const auto& region = checkRecord<ESM::Region>(state, regionType);
                const auto key = checkString(state, 2);
                if (key == "id")
                    pushString(state, region.mId.serializeText());
                else if (key == "name")
                    pushString(state, region.mName);
                else if (key == "mapColor")
                    LuaUtil::pushMathValue(state, Misc::Color::fromRGB(region.mMapColor));
                else if (key == "sleepList")
                    LuaUtil::pushRefId(state, region.mSleepList);
                else if (key == "weatherProbabilities")
                    pushWeatherProbabilities(state, region);
                else if (key == "sounds")
                {
                    lua_createtable(state, static_cast<int>(region.mSoundList.size()), 0);
                    int index = 1;
                    for (const auto& sound : region.mSoundList)
                    {
                        pushSoundRef(state, sound);
                        lua_rawseti(state, -2, index++);
                    }
                    LuaUtil::wrapReadOnly(state);
                }
                else
                {
                    lua_pushvalue(state, 2);
                    lua_rawget(state, lua_upvalueindex(1));
                }
                return 1;
            }>(lua, "__index", 1);
        }
        lua_pop(lua, 1);
        pushUserdata(lua, regionType, record);
    }

    void pushCoreRegionBindings(lua_State* lua)
    {
        lua_newtable(lua);
        addRecordFunctionBinding<ESM::Region>(lua);
        LuaUtil::wrapReadOnly(lua);
    }
}
