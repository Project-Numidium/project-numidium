#include "equipmentservice.hpp"

#include "call.hpp"
#include "worldbindings.hpp"

#include <components/debug/debuglog.hpp>

namespace LuaV2
{
    using namespace LuaUtil::Binding;

    void installCoverage(lua_State* lua, WorldBindings& view, int index)
    {
        luaL_checktype(lua, index, LUA_TFUNCTION);
        if (view.world().mEvaluating || view.mCoverage.state())
            throw std::invalid_argument("Equipment coverage is already configured or being evaluated");
        view.mCoverage = RegistryRef(lua, index);
        view.world().mEquipmentCoverage = [&view](const ObjectPtr& item, const std::string& primary) {
            std::set<std::string> slots{ primary };
            WorldEvaluation guard(view.world());
            try
            {
                runProtected(view.mCoverage.state(), [&](lua_State* state) {
                    view.mCoverage.push(state);
                    view.push(state, item);
                    pushString(state, primary);
                    call(state, 2, 1);
                    luaL_checktype(state, -1, LUA_TTABLE);
                    const int count = lua_objlen(state, -1);
                    if (count > 64)
                        throw std::invalid_argument("Too many equipment slots");
                    for (int i = 1; i <= count; ++i)
                    {
                        lua_rawgeti(state, -1, i);
                        const auto name = checkString(state, -1);
                        if (name.empty() || name.size() > 64 || name.find('\0') != name.npos)
                            throw std::invalid_argument("Invalid equipment slot");
                        slots.emplace(name);
                        lua_pop(state, 1);
                    }
                });
            }
            catch (const std::exception& e)
            {
                Log(Debug::Warning) << "Equipment coverage: " << e.what();
                slots.clear();
            }
            return slots;
        };
    }

    namespace
    {
        WorldBindings& bindings(lua_State* lua)
        {
            return *static_cast<WorldBindings*>(lua_touserdata(lua, lua_upvalueindex(1)));
        }

        int setCoverage(lua_State* lua)
        {
            installCoverage(lua, bindings(lua), 2);
            return 0;
        }

        int occupant(lua_State* lua)
        {
            auto& view = bindings(lua);
            auto& world = view.world();
            const auto actor = checkObject(lua, 2, view);
            const std::string slot(checkString(lua, 3));
            if (world.mEvaluating)
                throw std::invalid_argument("Cannot recursively evaluate equipment coverage");
            if (const auto gear = world.find("equipment:" + actor->mState.mId))
                for (const auto& [primary, record] : gear->mState.mSlots)
                    if (auto item = world.equipped(actor->mState.mId, primary);
                        item && world.equipmentCoverage(item, primary).contains(slot))
                    {
                        view.push(lua, item);
                        return 1;
                    }
            lua_pushnil(lua);
            return 1;
        }

        template <InventoryAction Action>
        int change(lua_State* lua)
        {
            auto& view = bindings(lua);
            auto& world = view.world();
            const auto actor = checkObject(lua, 2, view);
            const auto item = checkObject(lua, 3, view);
            const auto& state = item->mState;
            if (!state.mStack)
                throw std::invalid_argument("Expected an inventory item");
            InventoryRequest request{ Action, state.mId, {}, state.mStack->mSlot, state.mStack->mCount, state.mRevision };
            if constexpr (Action == InventoryAction::Equip)
                request.mSlot = checkString(lua, 4);
            lua_pushboolean(lua, !world.mEvaluating && world.mExecuteInventory
                && world.mExecuteInventory(actor->mState.mId, request, true));
            return 1;
        }
    }

    void registerEquipmentService(Runtime& runtime, WorldBindings& view)
    {
        runtime.registerService(Role::Server, "EquipmentService", [&](lua_State* lua) {
            lua_pushlightuserdata(lua, &view);
            setFunction<setCoverage>(lua, "SetCoverageResolver", 1);
            lua_pushlightuserdata(lua, &view);
            setFunction<occupant>(lua, "GetOccupant", 1);
            lua_pushlightuserdata(lua, &view);
            setFunction<change<InventoryAction::Equip>>(lua, "Equip", 1);
            lua_pushlightuserdata(lua, &view);
            setFunction<change<InventoryAction::Unequip>>(lua, "Unequip", 1);
            view.mEquipmentRequested.push(lua);
            lua_setfield(lua, -2, "Requested");
            view.mEquipmentChanged.push(lua);
            lua_setfield(lua, -2, "Changed");
        });
    }
}
