#include "inventoryservice.hpp"
#include "call.hpp"
#include "crime.hpp"
#include "datatypes/math.hpp"
#include "inventory.hpp"
#include "itemservice.hpp"
#include "equipmentservice.hpp"
#include "sessionrules.hpp"
#include "morrowindrecords.hpp"
#include "worldbindings.hpp"

#include <algorithm>
#include <cmath>
#include <vector>
#include <components/debug/debuglog.hpp>
#include <luav2/inventoryrules.hpp>

namespace LuaV2
{
    using namespace LuaUtil::Binding;

    namespace
    {
        using Action = InventoryAction;
        constexpr std::string_view actions[] = { "Open", "Close", "Transfer", "TakeAll", "Pickup", "Drop", "Split",
            "Merge", "Equip", "Unequip", "Use", "Create", "Destroy", "CheckAccess" };

        void pushEquipmentChange(lua_State* lua, WorldBindings& view, const World::EquipmentChange& change)
        {
            lua_newtable(lua);
            view.push(lua, change.mActor);
            lua_setfield(lua, -2, "Actor");
            pushString(lua, change.mItem->mState.mId);
            lua_setfield(lua, -2, "ItemId");
            if (change.mItem->mValid)
            {
                view.push(lua, change.mItem);
                lua_setfield(lua, -2, "Item");
            }
            pushString(lua, change.mSlot);
            lua_setfield(lua, -2, "Slot");
            pushString(lua, actions[static_cast<unsigned>(change.mAction)]);
            lua_setfield(lua, -2, "Action");
            lua_setreadonly(lua, -1, true);
        }

        void installEquipmentEvents(lua_State* lua, WorldBindings& view)
        {
            view.mEquipmentRequested.push(lua);
            lua_setfield(lua, -2, "EquipmentRequested");
            view.mEquipmentChanged.push(lua);
            lua_setfield(lua, -2, "EquipmentChanged");

            view.world().mEquipmentRequested = [&view](const World::EquipmentChange& change) {
                bool handled = false;
                const bool allowed = view.mEquipmentRequested.approve(
                    [&](lua_State* state) { pushEquipmentChange(state, view, change); },
                    [&](lua_State* state) {
                        if (lua_type(state, -1) == LUA_TSTRING && checkString(state, -1) == "Handled")
                        {
                            handled = true;
                            return true;
                        }
                        return lua_isnil(state, -1) || checkBoolean(state, -1);
                    });
                if (!allowed)
                    return World::EquipmentDecision::Deny;
                return handled ? World::EquipmentDecision::Handled : World::EquipmentDecision::Allow;
            };
            view.world().mEquipmentChanged = [&view](const World::EquipmentChange& change) {
                view.mEquipmentChanged.emit([&](lua_State* state) { pushEquipmentChange(state, view, change); });
            };
        }

        int getItemReach(lua_State* lua)
        {
            auto& view = *static_cast<WorldBindings*>(lua_touserdata(lua, lua_upvalueindex(1)));
            const auto actor = checkObject(lua, 2, view);
            if (!isA(actor->mState.mKind, "Actor"))
                throw std::invalid_argument("Expected an actor");
            lua_pushnumber(lua, view.itemReachFor(actor));
            return 1;
        }

        int request(lua_State* lua);
        int execute(lua_State* lua);
        int transferItems(lua_State* lua);
        int createItem(lua_State* lua);
        int setItemState(lua_State* lua);
        int resolve(lua_State* lua);
        void installRules(lua_State* lua, WorldBindings& view);
    }

    void WorldBindings::dispatchInventoryTransaction(const InventoryTransaction& event)
    {
        const auto pushEvent = [&](lua_State* lua) {
            lua_newtable(lua);
            pushString(lua, event.mActor);
            lua_setfield(lua, -2, "ActorId");
            pushString(lua, actions[static_cast<unsigned>(event.mAction)]);
            lua_setfield(lua, -2, "Action");
            lua_pushnumber(lua, event.mSequence);
            lua_setfield(lua, -2, "Sequence");
            Math::push(lua, Math::vector3(event.mPosition));
            lua_setfield(lua, -2, "Position");
            lua_pushboolean(lua, event.mAcquired);
            lua_setfield(lua, -2, "Acquired");

            lua_createtable(lua, static_cast<int>(event.mItems.size()), 0);
            int index = 1;
            for (const auto& item : event.mItems)
            {
                lua_newtable(lua);
                push(lua, world().record(item.mRecord));
                lua_setfield(lua, -2, "Record");
                lua_pushnumber(lua, item.mCount);
                lua_setfield(lua, -2, "Count");
                if (world().authority())
                {
                    pushString(lua, item.mRecord.starts_with("record:") ? item.mRecord.substr(7) : item.mRecord);
                    lua_setfield(lua, -2, "RecordId");
                    pushString(lua, item.mItem);
                    lua_setfield(lua, -2, "ItemId");
                    pushString(lua, item.mSourceItem);
                    lua_setfield(lua, -2, "SourceItemId");
                    pushString(lua, item.mSource);
                    lua_setfield(lua, -2, "SourceId");
                    pushString(lua, item.mDestination);
                    lua_setfield(lua, -2, "DestinationId");
                }
                if (!item.mItem.empty())
                {
                    const auto stack = world().find(item.mItem);
                    if (stack && stack->mState.mStack && stack->mState.mParent == "inventory:" + event.mActor)
                    {
                        push(lua, stack);
                        lua_setfield(lua, -2, "Item");
                    }
                }
                lua_setreadonly(lua, -1, true);
                lua_rawseti(lua, -2, index++);
            }
            lua_setreadonly(lua, -1, true);
            lua_setfield(lua, -2, "Items");
            if (world().authority())
            {
                lua_createtable(lua, static_cast<int>(event.mAssignments.size()), 0);
                int assignment = 1;
                for (const auto& change : event.mAssignments)
                {
                    lua_newtable(lua);
                    pushString(lua, change.mActor);
                    lua_setfield(lua, -2, "ActorId");
                    pushString(lua, change.mItem);
                    lua_setfield(lua, -2, "ItemId");
                    pushString(lua, change.mRecord.starts_with("record:") ? change.mRecord.substr(7) : change.mRecord);
                    lua_setfield(lua, -2, "RecordId");
                    pushString(lua, actions[static_cast<unsigned>(change.mAction)]);
                    lua_setfield(lua, -2, "Action");
                    lua_setreadonly(lua, -1, true);
                    lua_rawseti(lua, -2, assignment++);
                }
                lua_setreadonly(lua, -1, true);
                lua_setfield(lua, -2, "EquipmentChanges");
            }
            lua_setreadonly(lua, -1, true);
        };
        mInventoryCommitted.emit(pushEvent);
        if (event.mAcquired)
            mItemsAcquired.emit(pushEvent);
    }

    void registerInventoryService(Runtime& runtime, WorldBindings& view)
    {
        registerItemService(runtime, view);
        registerEquipmentService(runtime, view);
        runtime.registerService(Role::Client, "InventoryService", [&](lua_State* lua) {
            lua_pushlightuserdata(lua, &view);
            setFunction<getItemReach>(lua, "GetItemReach", 1);
            lua_pushlightuserdata(lua, &view);
            setFunction<request>(lua, "Request", 1);
            view.mInventoryCommitted.push(lua);
            lua_setfield(lua, -2, "TransactionCommitted");
            view.mItemsAcquired.push(lua);
            lua_setfield(lua, -2, "ItemsAcquired");
            view.mInventoryOpened.push(lua);
            lua_setfield(lua, -2, "Opened");
            view.mInventoryResolved.push(lua);
            lua_setfield(lua, -2, "Resolved");
        });
        runtime.registerService(Role::Server, "InventoryService", [&](lua_State* lua) {
            lua_pushlightuserdata(lua, &view);
            setFunction<getItemReach>(lua, "GetItemReach", 1);
            lua_pushlightuserdata(lua, &view);
            setFunction<execute>(lua, "Execute", 1);
            lua_pushlightuserdata(lua, &view);
            setFunction<createItem>(lua, "CreateItem", 1);
            lua_pushlightuserdata(lua, &view);
            setFunction<transferItems>(lua, "TransferItems", 1);
            lua_pushlightuserdata(lua, &view);
            setFunction<setItemState>(lua, "SetItemState", 1);
            view.mInventoryCommitted.push(lua);
            lua_setfield(lua, -2, "TransactionCommitted");
            view.mItemsAcquired.push(lua);
            lua_setfield(lua, -2, "ItemsAcquired");
            view.mItemConsumed.push(lua);
            lua_setfield(lua, -2, "ItemConsumed");
            view.mItemTaken.push(lua);
            lua_setfield(lua, -2, "ItemTaken");
            lua_pushlightuserdata(lua, &view);
            setFunction<resolve>(lua, "Resolve", 1);
            view.mInventoryService = RegistryRef(lua, -1);
            installEquipmentEvents(lua, view);
            installRules(lua, view);
            if (!sessionRules(view.world().mRecords))
                installCrimeRules(lua, view);
        });
    }

    namespace
    {
        InventoryRequest read(lua_State* lua, WorldBindings& view, int index)
        {
            InventoryRequest result;
            const auto action = std::ranges::find(actions, checkString(lua, index));
            if (action == std::end(actions))
                throw std::invalid_argument("Unknown inventory action");
            result.mAction = static_cast<Action>(action - actions);
            if (result.mAction == Action::Close)
                return result;

            if (result.mAction == Action::Create)
                result.mTarget = "record:" + std::string(checkString(lua, index + 1));
            else
            {
                const auto item = checkObject(lua, index + 1, view);
                result.mTarget = item->mState.mId;
                result.mRevision = item->mState.mRevision;
                if (item->mState.mStack && result.mAction != Action::Use)
                    result.mCount = item->mState.mStack->mCount;
            }
            if (!lua_isnoneornil(lua, index + 2))
            {
                const double count = checkNumber(lua, index + 2);
                if (!(count >= 1 && count <= INT32_MAX && std::floor(count) == count))
                    throw std::invalid_argument("Expected a positive integral count");
                result.mCount = static_cast<std::uint32_t>(count);
            }
            if (!lua_isnoneornil(lua, index + 3))
            {
                const auto destination = checkObject(lua, index + 3, view);
                result.mDestination = destination->mState.mId;
                result.mDestinationRevision = destination->mState.mRevision;
            }
            if (!lua_isnoneornil(lua, index + 4))
                result.mSlot = checkString(lua, index + 4);
            if (result.mSlot.size() > 64)
                throw std::invalid_argument("Invalid slot");
            if (!lua_isnoneornil(lua, index + 5))
            {
                if (result.mAction != Action::Drop && result.mAction != Action::Pickup)
                    throw std::invalid_argument("Only Drop and Pickup accept a world point");
                result.mFocus.mHit = Math::readPoint(lua, index + 5, 1e8);
            }
            return result;
        }

        int request(lua_State* lua)
        {
            auto& view = *static_cast<WorldBindings*>(lua_touserdata(lua, lua_upvalueindex(1)));
            auto input = read(lua, view, 2);
            auto& pending = view.world().mInventoryRequests;
            if (input.mAction >= Action::Create || pending.size() >= 16
                || view.world().mNextInventoryRequest == UINT32_MAX)
                lua_pushnil(lua);
            else
            {
                input.mSequence = ++view.world().mNextInventoryRequest;
                lua_pushnumber(lua, input.mSequence);
                pending.push_back(std::move(input));
            }
            return 1;
        }

        int resolve(lua_State* lua)
        {
            auto& view = *static_cast<WorldBindings*>(lua_touserdata(lua, lua_upvalueindex(1)));
            auto& world = view.world();
            const auto inventory = checkObject(lua, 2, view);
            const int level = lua_isnoneornil(lua, 3) ? 1 : checkInteger(lua, 3);
            if (!world.mInventorySystem || world.mEvaluating || inventory->mState.mKind != Kind::Inventory
                || level < 1 || level > 65535)
                throw std::invalid_argument("Expected a live inventory and a level from 1 to 65535");
            if (!inventory->mState.mResolved)
            {
                world.mInventorySystem->resolve(inventory, level);
                world.mInventorySystem->updateLoad(inventory->mState.mParent);
                world.mInventoryDirty = true;
            }
            return 0;
        }

        int transferItems(lua_State* lua)
        {
            auto& view = *static_cast<WorldBindings*>(lua_touserdata(lua, lua_upvalueindex(1)));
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

        int createItem(lua_State* lua)
        {
            auto& view = *static_cast<WorldBindings*>(lua_touserdata(lua, lua_upvalueindex(1)));
            auto* inventory = view.world().mInventorySystem;
            const auto actor = checkObject(lua, 2, view);
            InventoryRequest request{ Action::Create, "record:" + std::string(checkString(lua, 3)) };
            const auto count = checkInteger(lua, 4);
            if (!inventory || count < 1 || !inventory->isItemRecord(request.mTarget))
                return 0;
            request.mCount = static_cast<std::uint32_t>(count);
            auto stack = *inventory->catalog().mRecords.at(request.mTarget).mStack;
            Attributes properties;
            if (!lua_isnoneornil(lua, 5))
                readItemProperties(lua, 5, view, stack, properties);
            view.push(lua, inventory->createItem(actor, request, std::move(stack), std::move(properties)));
            return 1;
        }

        int setItemState(lua_State* lua)
        {
            auto& view = *static_cast<WorldBindings*>(lua_touserdata(lua, lua_upvalueindex(1)));
            auto& world = view.world();
            const auto item = checkObject(lua, 2, view);
            auto state = item->mState;
            if (!state.mStack)
                throw std::invalid_argument("Expected an item");
            readItemProperties(lua, 3, view, *state.mStack, state.mAttributes);
            updateItem(world, item, std::move(state));
            return 0;
        }

        int execute(lua_State* lua)
        {
            auto& view = *static_cast<WorldBindings*>(lua_touserdata(lua, lua_upvalueindex(1)));
            auto& world = view.world();
            const auto actor = checkObject(lua, 2, view);
            const auto input = read(lua, view, 3);
            lua_pushboolean(lua,
                !world.mEvaluating && world.mExecuteInventory
                    && world.mExecuteInventory(actor->mState.mId, input, true));
            return 1;
        }

        int lookupRecord(lua_State* lua)
        {
            auto& view = *static_cast<WorldBindings*>(lua_touserdata(lua, lua_upvalueindex(1)));
            view.push(lua, view.world().record("record:" + std::string(checkString(lua, 1))));
            return 1;
        }

        void installRules(lua_State* lua, WorldBindings& view)
        {
            if (const auto* rules = sessionRules(view.world().mRecords))
            {
                loadText(lua, rules->mInventory, "inventory policy");
                lua_pushlightuserdata(lua, &view);
                pushFunction<lookupRecord>(lua, 1);
                call(lua, 1, 6);
                if (lua_isfunction(lua, -1))
                    installCoverage(lua, view, -1);
                lua_pop(lua, 1);
                // A policy can declare which actor attributes invalidate its load calculation.
                if (lua_istable(lua, -1))
                {
                    std::vector<std::string> fields;
                    for (int i = 1; i <= lua_objlen(lua, -1); ++i)
                    {
                        lua_rawgeti(lua, -1, i);
                        fields.emplace_back(checkString(lua, -1));
                        lua_pop(lua, 1);
                    }
                    view.world().mActorAttributeChanged = [world = &view.world(), fields = std::move(fields)](
                                                              const std::string& id, std::string_view field) {
                        if (world->mInventorySystem && std::ranges::find(fields, field) != fields.end())
                            world->mInventorySystem->updateLoad(id);
                    };
                }
                lua_pop(lua, 1);
                if (lua_isfunction(lua, -1))
                {
                    view.mCapacity = RegistryRef(lua, -1);
                    view.world().mCalculateLoad = [&view](const ObjectPtr& actor, double weight) {
                        World::Load load{};
                        WorldEvaluation guard(view.world());
                        runProtected(view.mCapacity.state(), [&](lua_State* state) {
                            view.mCapacity.push(state);
                            view.push(state, actor);
                            lua_pushnumber(state, weight);
                            call(state, 2, 2);
                            load.mCapacity = static_cast<float>(checkNumber(state, -2));
                            load.mEncumbrance = static_cast<float>(checkNumber(state, -1));
                        });
                        return load;
                    };
                }
                lua_pop(lua, 1);
                view.mInitializeInventory = RegistryRef(lua, -1);
                view.mDecideInventory = RegistryRef(lua, -2);
                lua_pop(lua, 2);
                lua_setfield(lua, -2, "RegisterHandler");
            }
            else
            {
                loadText(lua, sTes3Inventory, "morrowind/inventory.lua");
                MorrowindRecords::pushEnums(lua);
                loadText(lua, sTes3Equipment, "morrowind/equipment.lua");
                call(lua, 0, 1);
                loadText(lua, sTes3Placement, "morrowind/placement.lua");
                call(lua, 0, 1);
                Math::pushVector3Library(lua);
                call(lua, 4, 3);
                view.mCapacity = RegistryRef(lua, -1);
                view.mDecideInventory = RegistryRef(lua, -2);
                lua_pop(lua, 2);
                lua_setfield(lua, -2, "RegisterHandler");

                view.world().mCalculateLoad = [&view](const ObjectPtr& actor, double weight) {
                    World::Load load{};
                    WorldEvaluation guard(view.world());
                    runProtected(view.mCapacity.state(), [&](lua_State* state) {
                        view.mCapacity.push(state);
                        view.push(state, actor);
                        const auto& settings = view.world().mGameSettings;
                        auto it = settings.find("fencumbrancestrmult");
                        const auto* multiplier = it == settings.end() ? nullptr : std::get_if<double>(&it->second);
                        lua_pushnumber(state, multiplier ? *multiplier : 5.);
                        lua_pushnumber(state, weight);

                        const auto& actors = view.world().mInventorySystem->catalog().mActors;
                        const auto base = actors.find(actor->mState.mRecord);
                        if (base != actors.end() && base->second.mAttributes.contains("Strength"))
                            lua_pushnumber(state, base->second.mAttributes.at("Strength"));
                        else
                            lua_pushnil(state);
                        call(state, 4, 2);
                        load.mCapacity = static_cast<float>(checkNumber(state, -2));
                        load.mEncumbrance = static_cast<float>(checkNumber(state, -1));
                    });
                    return load;
                };
            }
            view.world().mInventoryRule = [&view](const ObjectPtr& actor, const InventoryRequest& input,
                                              const ObjectPtr& item, const ObjectPtr& destination) {
                std::optional<World::InventoryDecision> result;
                std::string reason;
                try
                {
                    WorldEvaluation guard(view.world());
                    runProtected(view.mDecideInventory.state(), [&](lua_State* state) {
                        view.mDecideInventory.push(state);
                        view.push(state, actor);
                        pushString(state, actions[static_cast<unsigned>(input.mAction)]);
                        view.push(state, item);
                        view.push(state, destination);
                        pushString(state, input.mSlot);
                        lua_pushnumber(state, input.mCount);
                        lua_pushboolean(state, view.world().mNativeItemUse);
                        if (input.mAction == Action::Drop && input.mFocus.mHit)
                            Math::push(state, Math::vector3(*input.mFocus.mHit));
                        else
                            lua_pushnil(state);
                        lua_pushnumber(state, input.mAction == Action::Drop ? view.itemReachFor(actor) : 0.f);
                        const bool opening = input.mAction == Action::Open;
                        call(state, 9, opening ? 2 : 1);
                        if (opening)
                        {
                            if (lua_type(state, -1) == LUA_TSTRING)
                                reason = checkString(state, -1);
                            lua_pop(state, 1);
                        }
                        if (lua_type(state, -1) == LUA_TSTRING && checkString(state, -1) == "EquipOne")
                            result = World::InventoryDecision{ .mAction = Action::Equip, .mEquipOne = true };
                        else if (lua_type(state, -1) == LUA_TSTRING && checkString(state, -1) == "Equip")
                            result = World::InventoryDecision{ Action::Equip };
                        else if (input.mAction == Action::Use && lua_type(state, -1) == LUA_TSTRING
                            && checkString(state, -1) == "UseInPlace")
                            result = World::InventoryDecision{ .mAction = Action::Use, .mUseInPlace = true };
                        else if (input.mAction == Action::Use && lua_type(state, -1) == LUA_TSTRING
                            && checkString(state, -1) == "Craft")
                            result = World::InventoryDecision{ Action::Craft };
                        else if ((input.mAction == Action::Pickup || input.mAction == Action::Use)
                            && lua_type(state, -1) == LUA_TSTRING && checkString(state, -1) == "Read")
                            result = World::InventoryDecision{ Action::Read };
                        else if (input.mAction == Action::Drop && lua_isuserdata(state, -1))
                            result = World::InventoryDecision{ Action::Drop, Math::readPoint(state, -1, 1e8) };
                        else if (lua_isboolean(state, -1) && checkBoolean(state, -1))
                            result = World::InventoryDecision{ input.mAction };
                    });
                }
                catch (const std::exception& error)
                {
                    Log(Debug::Error) << "Inventory rule rejected request: " << error.what();
                    return std::optional<World::InventoryDecision>{};
                }
                if (!result && !reason.empty())
                    view.reportActivationRejection(item, reason);
                return result;
            };
        }
    }
}
