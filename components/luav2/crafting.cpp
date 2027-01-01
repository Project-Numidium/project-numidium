#include "crafting.hpp"

#include "inventory.hpp"
#include "morrowindrecords.hpp"
#include "recorddraft.hpp"
#include "worldbindings.hpp"

#include <algorithm>
#include <cmath>
#include <set>

namespace LuaV2
{
    using namespace LuaUtil::Binding;
    namespace
    {
        int craft(lua_State* lua);
        int produce(lua_State* lua);

        WorldBindings& bindings(lua_State* lua)
        {
            return *static_cast<WorldBindings*>(lua_touserdata(lua, lua_upvalueindex(1)));
        }
    }

    void registerCrafting(lua_State* lua, WorldBindings& view)
    {
        lua_pushlightuserdata(lua, &view);
        setFunction<craft>(lua, "Craft", 1);
        lua_pushlightuserdata(lua, &view);
        setFunction<produce>(lua, "Produce", 1);
        MorrowindRecords::pushEnums(lua);
        lua_setfield(lua, -2, "Enum");
        MorrowindRecords::pushCollections(lua, view);
        lua_setfield(lua, -2, "Records");
    }

    bool InventorySystem::knowsSpell(const ObjectPtr& bag, const std::string& spell) const
    {
        const auto player = catalog().mActors.find("record:player");
        const auto entry = catalog().mMagic.find("spell:" + spell);
        if (entry == catalog().mMagic.end() && !catalog().mSpells.contains(spell))
            return false;
        if (const auto it = bag->mPrivate.find("Spell:" + spell); it != bag->mPrivate.end())
            return std::get_if<bool>(&it->second) && std::get<bool>(it->second);
        return catalog().mSpells.contains(spell) && player != catalog().mActors.end()
            && player->second.mSpells.contains(spell);
    }

    int InventorySystem::maxCharge(const ObjectPtr& item) const
    {
        const auto enchantment = catalog().mEnchantments.find(item->mState.mRecord);
        if (enchantment == catalog().mEnchantments.end())
            return 0;
        const auto it = catalog().mEnchantmentCharges.find(enchantment->second);
        return it != catalog().mEnchantmentCharges.end() ? it->second : 0;
    }

    bool InventorySystem::craft(const CraftRequest& request)
    {
        const auto& actor = request.mActor;
        const auto bag = mWorld.find("inventory:" + actor->mState.mId);
        if (!mWorld.authority() || mWorld.mEvaluating || !bag || !bag->mState.mResolved
            || bag->mState.mRevision != request.mRevision || request.mPrice < 0)
            return false;

        const auto owned = [&](const ObjectPtr& item) {
            return item && item->mValid && item->mState.mStack && item->mState.mParent == bag->mState.mId
                && item->mState.mRevision != UINT32_MAX && isItemRecord(item->mState.mRecord);
        };

        Transaction transaction;
        transaction.mTouched.insert(bag->mState.mId);
        const auto consume = [&](const ObjectPtr& item, std::uint32_t count = 1) {
            auto state = item->mState;
            state.mStack->mCount -= count;
            if (state.mStack->mCount == 0)
                transaction.mRemovals.push_back(state.mId);
            else
            {
                ++state.mRevision;
                transaction.mWrites.emplace_back(std::move(state), item->mPrivate);
            }
        };

        const auto& tool = request.mTool;
        const auto& first = request.mFirst;
        const auto action = request.mAction;
        std::vector<ObjectState> definitions;
        // Keep the selected identity (including equipment and script references) on the changed portion.
        const auto split = [&](const ObjectPtr& item, std::uint32_t count) {
            auto state = item->mState;
            if (state.mStack->mCount > count)
            {
                auto remainder = state;
                remainder.mId = allocateId();
                remainder.mNetworkId = 0;
                remainder.mStack->mSlot.clear();
                remainder.mStack->mCount -= count;
                if (mWorld.mReplication.policy(state))
                    transaction.mSplits.emplace_back(item, remainder.mId);
                transaction.mWrites.emplace_back(std::move(remainder), item->mPrivate);
                state.mStack->mCount = count;
            }
            ++state.mRevision;
            return state;
        };
        const auto write = [&](const ObjectPtr& item, ObjectState state, bool restack = true) {
            if (restack && state.mStack->mSlot.empty())
            {
                transaction.mMergeTargets.clear();
                for (const auto& [id, node] : mWorld.objects())
                    if (node != item && node != tool && node != first && node->mState.mParent == state.mParent
                        && node->mState.mRecord == state.mRecord)
                        transaction.mMergeTargets.push_back(node);
                if (mergeTransfer(transaction, state, item))
                    return;
            }
            transaction.mWrites.emplace_back(std::move(state), item->mPrivate);
        };
        if (action == "Spellmaking")
        {
            if (!request.mVendor || request.mPrice <= 0 || !request.mProduct)
                return false;
            auto& spell = definitions.emplace_back(prepareRecord(*request.mProduct, true));
            auto data = bag->mPrivate;
            if (!data.emplace("Spell:" + spell.mId.substr(7), true).second)
                return false;
            transaction.mWrites.emplace_back(bag->mState, std::move(data));
        }
        else if (action == "Produce")
        {
            // Recipe policy and rolls belong to the server script. Apply all costs and output together.
            if (request.mInputs.empty() || !request.mAttempts || request.mAmount < 0
                || static_cast<unsigned>(request.mAmount) > request.mAttempts)
                return false;
            std::set<std::string> seen;
            for (const auto& input : request.mInputs)
            {
                if (!input || !input->mValid || input->mState.mParent != bag->mState.mId || !input->mState.mStack
                    || !input->mState.mStack->mSlot.empty() || input->mState.mStack->mCount < request.mAttempts
                    || input->mState.mRevision == UINT32_MAX || !seen.insert(input->mState.mId).second)
                    return false;
                consume(input, request.mAttempts);
            }
            if (request.mAmount)
            {
                if (!request.mProduct || !MorrowindRecords::collectionType(request.mProduct->mCollection).isA("ItemRecord"))
                    return false;
                definitions.emplace_back(prepareRecord(*request.mProduct, true));
            }
        }
        else if (action == "Condition")
        {
            // Apply one unit's condition change and its cost in the same transaction.
            // A zero delta still spends the consumable use selected by the server.
            if (!owned(first) || tool == first || (tool && (!owned(tool) || tool->mState.mStack->mLegacy.mCondition <= 0)))
                return false;
            const int current = first->mState.mStack->mLegacy.mCondition;
            const int maximum = prototype(first->mState.mRecord).mStack->mLegacy.mCondition;
            if (current < 0 || current >= maximum || request.mAmount < 0)
                return false;

            const auto changeOne = [&](const ObjectPtr& item, int condition, bool restack) {
                auto state = split(item, 1);
                state.mStack->mLegacy.mCondition = condition;
                write(item, std::move(state), restack);
            };
            if (request.mAmount)
                changeOne(first, current + std::min(request.mAmount, maximum - current), true);
            if (tool)
            {
                if (tool->mState.mStack->mLegacy.mCondition == 1)
                    consume(tool);
                else
                    changeOne(tool, tool->mState.mStack->mLegacy.mCondition - 1, false);
            }
        }
        else if (action == "Transform" || action == "Charge")
        {
            if (!owned(tool) || !owned(first) || tool == first || !tool->mState.mStack->mSlot.empty()
                || tool->mState.mStack->mCount == 0 || request.mAmount < 1
                || first->mState.mStack->mCount < static_cast<unsigned>(request.mAmount))
                return false;
            if (request.mEmptyTool)
            {
                auto empty = split(tool, 1);
                empty.mStack->mLegacy.mSoul.clear();
                write(tool, std::move(empty));
            }
            else
                consume(tool);
            if (!request.mFailed)
            {
                auto state = split(first, request.mAmount);
                if (action == "Transform")
                {
                    if (!request.mProduct || !request.mEnchantment || mWorld.mDynamicRecords.size() > 4094)
                        return false;
                    auto enchantment = prepareRecord(*request.mEnchantment, true);
                    auto draft = *request.mProduct;
                    draft.mFields["EnchantmentId"] = enchantment.mId.substr(7);
                    auto product = prepareRecord(std::move(draft), true, &enchantment);
                    // A transformed stack is a new item type. Never leave an equipment slot
                    // advertising the old record to observers.
                    if (!state.mStack->mSlot.empty())
                    {
                        const auto gear = mWorld.find("equipment:" + actor->mState.mId);
                        if (!gear || gear->mState.mRevision == UINT32_MAX)
                            return false;
                        auto slots = gear->mState;
                        if (!slots.mSlots.erase(state.mStack->mSlot))
                            return false;
                        ++slots.mRevision;
                        transaction.mEquipmentChanges.push_back({ actor, first, state.mStack->mSlot, InventoryAction::Unequip });
                        if (mWorld.mEquipmentRequested)
                        {
                            WorldEvaluation evaluating(mWorld);
                            if (mWorld.mEquipmentRequested(transaction.mEquipmentChanges.back())
                                != World::EquipmentDecision::Allow)
                                return false;
                        }
                        transaction.mWrites.emplace_back(std::move(slots), gear->mPrivate);
                        state.mStack->mSlot.clear();
                    }
                    state.mRecord = product.mId;
                    state.mName = product.mName;
                    state.mStack->mLegacy.mCharge = static_cast<float>(std::get<double>(enchantment.mAttributes.at("Charge")));
                    definitions.push_back(std::move(enchantment));
                    definitions.push_back(std::move(product));
                }
                else
                {
                    if (!std::isfinite(request.mCharge) || request.mCharge < 0)
                        return false;
                    state.mStack->mLegacy.mCharge = request.mCharge;
                }
                write(first, std::move(state));
            }
        }
        else
            return false;
        if (request.mVendor)
        {
            const auto vendor = mWorld.find("inventory:" + request.mVendor->mState.mId);
            if (!vendor || !stagePayment(transaction, bag, vendor, request.mPrice))
                return false;
        }
        // No definitions or inventory changes become visible until every check, including payment, has passed.
        for (auto& definition : definitions)
        {
            const bool existing = isItemRecord(definition.mId);
            const auto record = publishRecord(std::move(definition));
            if (action != "Produce")
                continue;

            auto result = prototype(record->mState.mId);
            result.mParent = bag->mState.mId;
            result.mId = allocateId();
            result.mStack->mCount = request.mAmount;
            if (existing)
            {
                for (const auto& [id, item] : mWorld.objects())
                {
                    const auto& state = item->mState;
                    if (state.mParent != result.mParent || state.mRecord != result.mRecord || !state.mStack
                        || state.mRevision == UINT32_MAX || !state.mAttributes.empty() || !item->mPrivate.empty()
                        || state.mStack->mCount > static_cast<unsigned>(INT32_MAX - request.mAmount)
                        || std::ranges::find(request.mInputs, item) != request.mInputs.end())
                        continue;
                    auto stack = *state.mStack;
                    stack.mCount = result.mStack->mCount;
                    if (stack == *result.mStack)
                    {
                        result = state;
                        ++result.mRevision;
                        result.mStack->mCount += request.mAmount;
                        break;
                    }
                }
            }
            transaction.mWrites.emplace_back(std::move(result), Attributes{});
        }
        commit(transaction);
        updateLoad(actor->mState.mId);
        return true;
    }

    namespace
    {
        int produce(lua_State* lua)
        {
            auto& view = bindings(lua);
            const auto revision = checkNumber(lua, 2);
            const int attempts = luaL_checkinteger(lua, 4);
            const int made = luaL_checkinteger(lua, 5);
            if (revision < 0 || revision > UINT32_MAX || attempts < 1 || made < 0 || made > attempts)
                throw std::invalid_argument("Invalid production quantities");
            CraftRequest request{ .mAction = "Produce",
                .mActor = checkObject(lua, 1, view),
                .mRevision = static_cast<std::uint32_t>(revision),
                .mAmount = made,
                .mAttempts = static_cast<std::uint32_t>(attempts) };
            luaL_checktype(lua, 3, LUA_TTABLE);
            const int count = lua_objlen(lua, 3);
            for (int i = 1; i <= count; ++i)
            {
                lua_rawgeti(lua, 3, i);
                request.mInputs.push_back(checkObject(lua, -1, view));
                lua_pop(lua, 1);
            }
            if (made)
                request.mProduct = readDraft(lua, view, 6, checkString(lua, 7));
            lua_pushboolean(lua, view.world().mInventorySystem->craft(request));
            return 1;
        }

        int craft(lua_State* lua)
        {
            auto& view = bindings(lua);
            const auto optional
                = [&](int index) { return lua_isnil(lua, index) ? ObjectPtr{} : checkObject(lua, index, view); };
            const auto revision = checkNumber(lua, 7);
            const auto price = checkNumber(lua, 8);
            const auto amount = checkNumber(lua, 9);
            if (revision < 0 || revision > UINT32_MAX || price < 0 || price > INT32_MAX || amount < 0
                || amount > INT32_MAX)
                throw std::invalid_argument("Invalid crafting transaction");
            CraftRequest request{ checkString(lua, 1), checkObject(lua, 2, view), optional(3), optional(4), optional(5),
                {}, lua_toboolean(lua, 6) != 0,
                static_cast<std::uint32_t>(revision), static_cast<int>(price), static_cast<int>(amount) };
            request.mFailed = lua_toboolean(lua, 12) != 0;
            if (request.mAction == "Charge")
                request.mCharge = static_cast<float>(checkNumber(lua, 10));
            else if (request.mAction == "Spellmaking")
                request.mProduct = readDraft(lua, view, 10, "Spells");
            else if (request.mAction == "Transform" && request.mFirst && !request.mFailed)
            {
                const auto record = view.world().record(request.mFirst->mState.mRecord);
                if (!record || !record->mDefinition)
                    throw std::invalid_argument("Missing enchantable item record");
                request.mProduct = readDraft(lua, view, 10, record->mDefinition->mType->mCollection);
                request.mEnchantment = readDraft(lua, view, 11, "Enchantments");
            }
            lua_pushboolean(lua, view.world().mInventorySystem->craft(request));
            return 1;
        }

    }
}
