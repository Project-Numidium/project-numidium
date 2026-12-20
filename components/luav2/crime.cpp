#include "crime.hpp"

#include "call.hpp"
#include "combat.hpp"
#include "inventory.hpp"

#include <components/misc/strings/algorithm.hpp>
#include <cmath>
#include <luav2/timerules.hpp>

namespace LuaV2
{
    using namespace LuaUtil::Binding;

    namespace
    {
        void projectViewerData(World& world, ObjectState& object, const ObjectPtr& viewer);
        int globalValue(lua_State* lua);
        int requestConversation(lua_State* lua);
        int findContainer(lua_State* lua);
        int transferItems(lua_State* lua);
        int itemValue(lua_State* lua);
        void pushAcquisition(lua_State* lua, WorldBindings& view, const ObjectPtr& actor,
            const ObjectPtr& item, const ObjectPtr& holder, const ObjectState& original, unsigned count);
    }

    void installCrimeRules(lua_State* lua, WorldBindings& view)
    {
        lua_pushlightuserdata(lua, &view);
        setFunction<transferItems>(lua, "TransferItems", 1);

        loadText(lua, sCrime, "morrowind/crime.lua");
        lua_pushvalue(lua, -2);
        lua_newtable(lua);
        pushActorOperations(lua, view);
        lua_pushlightuserdata(lua, &view);
        setFunction<globalValue>(lua, "Global", 1);
        lua_pushlightuserdata(lua, &view);
        setFunction<itemValue>(lua, "Value", 1);
        lua_pushlightuserdata(lua, &view);
        setFunction<requestConversation>(lua, "RequestConversation", 1);
        lua_pushlightuserdata(lua, &view);
        setFunction<findContainer>(lua, "FindContainer", 1);
        loadText(lua, sOwnership, "morrowind/ownership.lua");
        call(lua, 0, 1);
        call(lua, 3, 1);
        view.mCrime = RegistryRef(lua, -1);
        lua_pop(lua, 1);

        view.world().mProjectViewerData = [&world = view.world()](ObjectState& object, const ObjectPtr& viewer) {
            projectViewerData(world, object, viewer);
        };
        view.world().mItemTaken = [&view](const ObjectPtr& actor, const ObjectPtr& item,
                                     const ObjectPtr& holder, const ObjectState& original, unsigned count) {
            if (!item || !item->mValid)
                return;
            view.mItemTaken.emit([&](lua_State* state) {
                pushAcquisition(state, view, actor, item, holder, original, count);
            });
        };
    }

    namespace
    {
        void pushAcquisition(lua_State* lua, WorldBindings& view, const ObjectPtr& actor,
            const ObjectPtr& item, const ObjectPtr& holder, const ObjectState& original, unsigned count)
        {
            lua_newtable(lua);
            view.push(lua, actor);
            lua_setfield(lua, -2, "Actor");
            view.push(lua, item);
            lua_setfield(lua, -2, "Item");
            view.push(lua, holder);
            lua_setfield(lua, -2, "Source");
            lua_pushnumber(lua, count);
            lua_setfield(lua, -2, "Count");
            pushString(lua, original.mStack->mOwner);
            lua_setfield(lua, -2, "Owner");
            pushString(lua, original.mStack->mFaction);
            lua_setfield(lua, -2, "Faction");
            const auto& attributes = original.mAttributes;
            if (const auto rank = attributes.find("OwnerRank"); rank != attributes.end())
            {
                lua_pushnumber(lua, std::get<double>(rank->second));
                lua_setfield(lua, -2, "OwnerRank");
            }
            if (const auto global = attributes.find("OwnerGlobal"); global != attributes.end())
            {
                pushString(lua, std::get<std::string>(global->second));
                lua_setfield(lua, -2, "OwnerGlobal");
            }
            lua_setreadonly(lua, -1, true);
        }

        WorldBindings& bindings(lua_State* lua)
        {
            return *static_cast<WorldBindings*>(lua_touserdata(lua, lua_upvalueindex(1)));
        }

        // Only project inputs for this viewer. The shared Luau rule decides what they mean.
        void projectViewerData(World& world, ObjectState& object, const ObjectPtr& viewer)
        {
            const bool local = object.mId == viewer->mState.mId;
            const auto global = object.mAttributes.find("OwnerGlobal");
            if (!local && !object.mStack && global == object.mAttributes.end())
                return;
            const auto actor = world.find(viewer->mState.mActor);
            if (!actor)
                return;

            const auto copy = [&](const std::string& group, const char* name) {
                if (const auto it = actor->mMechanics.find(group); it != actor->mMechanics.end())
                    object.mViewerData.emplace(name, it->second);
            };
            if (local)
            {
                copy("FactionRanks", "FactionRanks");
                copy("Expelled", "Expelled");
                copy("Reputation", "Reputation");
                copy("SkillIncreases", "SkillIncreases");
                copy("PowerUses", "PowerUses");
                for (const auto& [key, fields] : actor->mMechanics)
                {
                    if (!key.starts_with("Effect"))
                        continue;
                    auto& effect = object.mViewerData[key];
                    for (const auto* field : { "Id", "Stat", "Power", "Remaining", "Source" })
                        if (const auto it = fields.find(field); it != fields.end())
                            effect.emplace(field, it->second);
                }
                const auto selected = actor->mMechanics.find("MWClass");
                if (selected != actor->mMechanics.end() && selected->second.contains("Custom"))
                {
                    auto& profile = object.mViewerData["MWClass"];
                    for (const auto& [key, value] : selected->second)
                        if (key == "Description" || key == "Specialization" || key == "Custom"
                            || key.starts_with("Major") || key.starts_with("Minor") || key.starts_with("Attribute"))
                            profile.emplace(key, value);
                }
            }
            if (object.mStack && object.mRecord.starts_with("record:"))
                copy("Stolen/" + Misc::StringUtils::lowerCase(object.mRecord.substr(7)), "Stolen");
            if (world.mReadGlobal && global != object.mAttributes.end())
                if (const auto* name = std::get_if<std::string>(&global->second); name && !name->empty())
                    object.mViewerData["Globals"][*name] = world.mReadGlobal(viewer, *name);
        }

        int globalValue(lua_State* lua)
        {
            auto& view = bindings(lua);
            auto& world = view.world();
            const auto actor = checkObject(lua, 1, view);
            const auto player = world.find("player:" + std::to_string(actor->mState.mNetworkId));
            lua_pushnumber(lua, world.mReadGlobal && player
                    ? world.mReadGlobal(player, std::string(checkString(lua, 2))) : 0.);
            return 1;
        }

        int itemValue(lua_State* lua)
        {
            auto& view = bindings(lua);
            const auto item = checkObject(lua, 1, view);
            const auto& values = view.world().mInventorySystem->catalog().mValues;
            const auto value = values.find(item->mState.mRecord);
            lua_pushinteger(lua, value == values.end() ? 0 : value->second);
            return 1;
        }

        int requestConversation(lua_State* lua)
        {
            auto& view = bindings(lua);
            const auto actor = checkObject(lua, 1, view);
            const auto npc = checkObject(lua, 2, view);
            view.world().mRequestedConversations.try_emplace(actor->mState.mId, npc->mState.mId);
            return 0;
        }

        int findContainer(lua_State* lua)
        {
            auto& view = bindings(lua);
            const auto actor = checkObject(lua, 1, view);
            auto& find = view.world().mMarkerContainer;
            view.push(lua, find ? find(actor, checkString(lua, 2), checkString(lua, 3), checkBoolean(lua, 4)) : nullptr);
            return 1;
        }

        int transferItems(lua_State* lua)
        {
            auto& view = bindings(lua);
            const auto actor = checkObject(lua, 2, view);
            luaL_checktype(lua, 3, LUA_TTABLE);
            const auto size = lua_objlen(lua, 3);
            std::vector<InventorySystem::Transfer> entries;
            for (int i = 1; i <= size; ++i)
            {
                lua_rawgeti(lua, 3, i);
                luaL_checktype(lua, -1, LUA_TTABLE);
                lua_getfield(lua, -1, "Item");
                lua_getfield(lua, -2, "Recipient");
                lua_getfield(lua, -3, "Count");
                const double count = checkNumber(lua, -1);
                if (!(count >= 1 && count <= INT32_MAX && std::floor(count) == count))
                    throw std::invalid_argument("Invalid transfer count");
                entries.push_back({ checkObject(lua, -3, view),
                    lua_isnil(lua, -2) ? nullptr : checkObject(lua, -2, view), static_cast<unsigned>(count) });
                lua_pop(lua, 4);
            }
            auto* inventory = view.world().mInventorySystem;
            lua_pushboolean(lua, inventory && inventory->transfer(actor, entries));
            return 1;
        }
    }
}
