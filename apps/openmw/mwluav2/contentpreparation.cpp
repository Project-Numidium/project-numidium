#include "contentpreparation.hpp"

#include <algorithm>
#include <cmath>

#include <components/esm/attr.hpp>
#include <components/esm/gameformat.hpp>
#include <components/esm3/loaddoor.hpp>
#include <components/esm3/loadgmst.hpp>
#include <components/esm3/loadmgef.hpp>
#include <components/esm3/loadskil.hpp>
#include <components/esm3/loadstat.hpp>
#include <components/luav2/content.hpp>
#include <components/luav2/runtime.hpp>

#include "../mwbase/world.hpp"
#include "../mwlua/stats.hpp"
#include "../mwlua/types/types.hpp"
#include "../mwlua/weatherbindings.hpp"
#include "../mwworld/esmstore.hpp"
#include "../mwworld/weather.hpp"

namespace LuaV2
{
    namespace
    {
        using namespace LuaUtil::Binding;

        template <class Apply>
        void forEachDraft(lua_State* lua, const char* group, Apply apply)
        {
            lua_getfield(lua, -1, group);
            lua_pushnil(lua);
            while (lua_next(lua, -2))
            {
                apply(ESM::RefId::stringRefId(checkString(lua, -2)));
                lua_pop(lua, 1);
            }
            lua_pop(lua, 1);
        }

        void applySettings(lua_State* lua, MWWorld::ESMStore& store)
        {
            auto& settings = store.getWritable<ESM::GameSetting>();
            forEachDraft(lua, "gameSettings", [&](ESM::RefId id) {
                ESM::GameSetting record{};
                const auto* previous = settings.search(id);
                if (previous)
                    record = *previous;
                record.mId = id;
                if (lua_type(lua, -1) == LUA_TSTRING)
                {
                    record.mValue.setType(ESM::VT_String);
                    record.mValue.setString(std::string(checkString(lua, -1)));
                }
                else
                {
                    const double value = checkNumber(lua, -1);
                    const bool preferFloat
                        = previous ? previous->mValue.getType() == ESM::VT_Float : id.startsWith("f");
                    if (preferFloat || std::trunc(value) != value || value < INT32_MIN || value > INT32_MAX)
                    {
                        record.mValue.setType(ESM::VT_Float);
                        record.mValue.setFloat(static_cast<float>(value));
                    }
                    else
                    {
                        record.mValue.setType(ESM::VT_Int);
                        record.mValue.setInteger(static_cast<int>(value));
                    }
                }
                settings.insertStatic(record);
            });
        }

        void applyStats(lua_State* lua, MWWorld::ESMStore& store)
        {
            forEachDraft(lua, "attributes", [&](ESM::RefId id) {
                auto attribute = MWLua::tableToAttribute(lua, -1);
                attribute.mId = id;
                store.getWritable<ESM::Attribute>().insertStatic(attribute);
            });

            auto& skills = store.getWritable<ESM::Skill>();
            forEachDraft(lua, "skills", [&](ESM::RefId id) {
                const auto* original = skills.search(id);
                if (!original)
                    return;
                auto skill = MWLua::tableToSkill(lua, -1);
                skill.mId = id;
                skill.mRecordFlags = original->mRecordFlags;
                skill.mDescription = original->mDescription;
                skill.mData = original->mData;
                skills.insertStatic(skill);
            });

            auto& effects = store.getWritable<ESM::MagicEffect>();
            forEachDraft(lua, "magicEffects", [&](ESM::RefId id) {
                if (const auto* original = effects.search(id))
                {
                    auto effect = *original;
                    effect.mName = checkString(lua, -1);
                    effects.insertStatic(effect);
                }
            });
        }

        void applyMarkers(lua_State* lua, MWWorld::ESMStore& store)
        {
            auto& doors = store.getWritable<ESM::Door>();
            forEachDraft(lua, "doors", [&](ESM::RefId id) {
                if (doors.search(id))
                    return;
                auto door = MWLua::tableToDoor(lua, -1);
                door.mId = id;
                doors.insertStatic(door);
            });

            auto& statics = store.getWritable<ESM::Static>();
            forEachDraft(lua, "statics", [&](ESM::RefId id) {
                if (statics.search(id))
                    return;
                auto marker = MWLua::tableToStatic(lua, -1);
                marker.mId = id;
                statics.insertStatic(marker);
            });
        }
    }

    void prepareContent(Runtime& runtime, MWBase::World& world)
    {
        const auto& formats = world.getGameFormats();
        if (std::ranges::find(formats, ESM::GameFormat::TES3) == formats.end())
            return;

        auto& store = world.getStore();
        runtime.withState([&](lua_State* lua) {
            lua_newtable(lua);
            for (const auto& setting : store.get<ESM::GameSetting>())
                addGameSetting(lua, setting);
            prepareTes3Content(lua);
            applySettings(lua, store);
            applyStats(lua, store);
            applyMarkers(lua, store);
            forEachDraft(lua, "weathers", [&](ESM::RefId id) {
                auto weather = MWLua::tableToWeather(lua, -1);
                weather.mId = id;
                world.getAllWeather().insertStatic(weather);
            });
        });
    }
}
