#include "corebindings.hpp"
#include "nativefunction.hpp"

#include <stdexcept>

#include <components/debug/debuglog.hpp>
#include <components/lua/l10n.hpp>
#include <components/lua/luastate.hpp>
#include <components/lua/serialization.hpp>
#include <components/lua/util.hpp>
#include <components/misc/strings/algorithm.hpp>
#include <components/misc/strings/lower.hpp>
#include <components/settings/values.hpp>
#include <components/version/version.hpp>

#include "../mwbase/environment.hpp"
#include "../mwbase/statemanager.hpp"
#include "../mwbase/world.hpp"
#include "../mwworld/datetimemanager.hpp"
#include "../mwworld/esmstore.hpp"

#include "context.hpp"
#include "coremwscriptbindings.hpp"
#include "dialoguebindings.hpp"
#include "factionbindings.hpp"
#include "landbindings.hpp"
#include "luaevents.hpp"
#include "magicbindings.hpp"
#include "regionbindings.hpp"
#include "soundbindings.hpp"
#include "stats.hpp"
#include "weatherbindings.hpp"

namespace MWLua
{
    static void pushContentFilesBindings(lua_State* lua)
    {
        const auto& contentList = MWBase::Environment::get().getWorld()->getContentFiles();
        lua_newtable(lua);
        lua_createtable(lua, static_cast<int>(contentList.size()), 0);
        int index = 1;
        for (const auto& file : contentList)
        {
            LuaUtil::Binding::pushString(lua, Misc::StringUtils::lowerCase(file));
            lua_rawseti(lua, -2, index++);
        }
        LuaUtil::wrapReadOnly(lua);
        lua_setfield(lua, -2, "list");
        Native::bind(lua, "indexOf", [&contentList](std::string_view contentFile) -> std::optional<int64_t> {
            for (size_t i = 0; i < contentList.size(); ++i)
                if (Misc::StringUtils::ciEqual(contentList[i], contentFile))
                    return LuaUtil::toLuaIndex(static_cast<int64_t>(i));
            return std::nullopt;
        });
        Native::bind(lua, "has", [&contentList](std::string_view contentFile) -> bool {
            for (size_t i = 0; i < contentList.size(); ++i)
                if (Misc::StringUtils::ciEqual(contentList[i], contentFile))
                    return true;
            return false;
        });
        LuaUtil::wrapReadOnly(lua);
    }

    void addCoreTimeBindings(lua_State* lua, const Context& context)
    {
        MWWorld::DateTimeManager* timeManager = MWBase::Environment::get().getWorld()->getTimeManager();

        Native::bind(lua, "getSimulationTime", [timeManager]() { return timeManager->getSimulationTime(); });
        Native::bind(lua, "getSimulationTimeScale", [timeManager]() { return timeManager->getSimulationTimeScale(); });
        Native::bind(lua, "getGameTime", [timeManager]() { return timeManager->getGameTime(); });
        Native::bind(lua, "getGameTimeScale", [timeManager]() { return timeManager->getGameTimeScale(); });
        Native::bind(lua, "isWorldPaused", [timeManager]() { return timeManager->isPaused(); });
        Native::bind(lua, "getRealTime", []() { return LuaUtil::getRealTime(); });

        if (context.mType != Context::Global)
            Native::bind(lua, "getRealFrameDuration", []() { return MWBase::Environment::get().getFrameDuration(); });
    }

    void pushCorePackage(const Context& context)
    {
        using namespace LuaUtil::Binding;
        lua_State* lua = context.mLua->unsafeState();
        const std::string cache = "Numidium.Core." + std::string(context.typeName());
        lua_getfield(lua, LUA_REGISTRYINDEX, cache.c_str());
        if (!lua_isnil(lua, -1))
            return;
        lua_pop(lua, 1);
        lua_newtable(lua);
        Native::push(lua, Version::getLuaApiRevision());
        lua_setfield(lua, -2, "API_REVISION");
        pushContentFilesBindings(lua);
        lua_setfield(lua, -2, "contentFiles");
        Native::bind(lua, "getFormId", [](std::string_view contentFile, unsigned int index) -> std::string {
            const std::vector<std::string>& contentList = MWBase::Environment::get().getWorld()->getContentFiles();
            for (size_t i = 0; i < contentList.size(); ++i)
                if (Misc::StringUtils::ciEqual(contentList[i], contentFile))
                    return ESM::RefId(ESM::FormId{ index, int(i) }).serializeText();
            throw std::runtime_error("Content file not found: " + std::string(contentFile));
        });
        const auto setPackage = [lua](const char* name, const char* key, auto pushPackage) {
            lua_getfield(lua, LUA_REGISTRYINDEX, key);
            if (lua_isnil(lua, -1))
            {
                lua_pop(lua, 1);
                pushPackage();
                lua_pushvalue(lua, -1);
                lua_setfield(lua, LUA_REGISTRYINDEX, key);
            }
            lua_setfield(lua, -2, name);
        };
        if (context.mType != Context::Load)
        {
            Native::bind(lua, "quit", [lua = context.mLua]() {
                Log(Debug::Warning) << "Quit requested by a Lua script.\n" << lua->debugTraceback();
                MWBase::Environment::get().getStateManager()->requestQuit();
            });
            addCoreTimeBindings(lua, context);

            setPackage("magic", "numidium_core_magic", [lua] { pushCoreMagicBindings(lua); });

            setPackage("stats", "numidium_core_stats", [lua] { pushCoreStatsBindings(lua); });

            setPackage("mwscripts", "numidium_core_mwscripts", [lua] { pushCoreMwScriptBindings(lua); });

            setPackage("land", "numidium_core_land", [lua] { pushCoreLandBindings(lua); });

            setPackage("weather", "numidium_core_weather", [lua] { pushCoreWeatherBindings(lua); });

            setPackage("factions", "numidium_core_factions", [lua] { pushCoreFactionBindings(lua); });
            setPackage("regions", "numidium_core_regions", [lua] { pushCoreRegionBindings(lua); });
            setPackage("dialogue", "numidium_core_dialogue", [lua] { pushCoreDialogueBindings(lua); });

            setFunction<+[](lua_State* state) -> int {
                const auto& store = MWBase::Environment::get().getESMStore()->get<ESM::GameSetting>();
                const auto* gmst = store.search(std::string(checkString(state, 1)));
                if (!gmst)
                    lua_pushnil(state);
                else
                {
                    const auto& value = gmst->mValue;
                    switch (value.getType())
                    {
                        case ESM::VT_Float:
                            lua_pushnumber(state, value.getFloat());
                            break;
                        case ESM::VT_Short:
                        case ESM::VT_Long:
                        case ESM::VT_Int:
                            lua_pushinteger(state, value.getInteger());
                            break;
                        case ESM::VT_String:
                            pushString(state, value.getString());
                            break;
                        default:
                            lua_pushnil(state);
                            break;
                    }
                }
                return 1;
            }>(lua, "getGMST");

            Native::bind(lua, "sendGlobalEvent", [context](std::string eventName, Native::Value eventData) {
                if (context.mType == Context::Menu
                    && MWBase::Environment::get().getStateManager()->getState() == MWBase::StateManager::State_NoGame)
                    throw std::logic_error("Can't send global events when no game is loaded");
                if (lua_isnone(eventData.lua, eventData.index))
                    lua_pushnil(eventData.lua);
                context.mLuaEvents->addGlobalEvent(
                    { std::move(eventName), LuaUtil::serialize(eventData.lua, eventData.index, context.mSerializer) });
            });
            if (context.mType != Context::Menu)
                setPackage("sound", "numidium_core_sound", [context] { pushCoreSoundBindings(context); });
        }
        setPackage("l10n", "numidium_core_l10n",
            [lua]() { LuaUtil::pushL10nLoader(lua, MWBase::Environment::get().getL10nManager()); });
        Native::bind(lua, "getGameDifficulty", []() { return Settings::game().mDifficulty.get(); });

        LuaUtil::wrapReadOnly(lua);
        lua_pushvalue(lua, -1);
        lua_setfield(lua, LUA_REGISTRYINDEX, cache.c_str());
    }
}
