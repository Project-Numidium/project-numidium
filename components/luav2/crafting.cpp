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
        int charge(lua_State* lua);
        int soulCharge(lua_State* lua);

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
        lua_pushlightuserdata(lua, &view);
        setFunction<charge>(lua, "Charge", 1);
        lua_pushlightuserdata(lua, &view);
        setFunction<soulCharge>(lua, "SoulCharge", 1);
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

        const auto usable = [&](const ObjectPtr& item) {
            if (!item || !item->mValid || !item->mState.mStack || item->mState.mParent != bag->mState.mId
                || !isItemRecord(item->mState.mRecord) || item->mState.mRevision == UINT32_MAX)
                return false;
            const auto& stack = *item->mState.mStack;
            return stack.mSlot.empty() && stack.mScript.empty() && stack.mFaction.empty()
                && (stack.mOwner.empty() || stack.mOwner == "player") && item->mState.mRecord != "record:gold_001";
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
            const auto owned = [&](const ObjectPtr& item) {
                return item && item->mValid && item->mState.mStack && item->mState.mParent == bag->mState.mId
                    && item->mState.mRevision != UINT32_MAX && isItemRecord(item->mState.mRecord);
            };
            if (!owned(first) || tool == first || (tool && (!owned(tool) || tool->mState.mStack->mCondition <= 0)))
                return false;
            const int current = first->mState.mStack->mCondition;
            const int maximum = prototype(first->mState.mRecord).mStack->mCondition;
            if (current < 0 || current >= maximum || request.mAmount < 0)
                return false;

            // Keep the selected object's identity (including equipped and scripted references).
            const auto changeOne = [&](const ObjectPtr& item, int condition, bool restack) {
                auto state = item->mState;
                if (state.mStack->mCount > 1)
                {
                    auto remainder = state;
                    remainder.mId = allocateId();
                    remainder.mNetworkId = 0;
                    remainder.mStack->mSlot.clear();
                    --remainder.mStack->mCount;
                    if (mWorld.mReplication.policy(state))
                        transaction.mSplits.emplace_back(item, remainder.mId);
                    transaction.mWrites.emplace_back(std::move(remainder), item->mPrivate);
                    state.mStack->mCount = 1;
                }
                state.mStack->mCondition = condition;
                ++state.mRevision;
                if (restack && state.mStack->mSlot.empty())
                {
                    for (const auto& [id, node] : mWorld.objects())
                        if (node != item && node->mState.mParent == state.mParent && node->mState.mRecord == state.mRecord)
                            transaction.mMergeTargets.push_back(node);
                    if (mergeTransfer(transaction, state, item))
                        return;
                }
                transaction.mWrites.emplace_back(std::move(state), item->mPrivate);
            };
            if (request.mAmount)
                changeOne(first, current + std::min(request.mAmount, maximum - current), true);
            if (tool)
            {
                if (tool->mState.mStack->mCondition == 1)
                    consume(tool);
                else
                    changeOne(tool, tool->mState.mStack->mCondition - 1, false);
            }
        }
        else if (!usable(tool) || !usable(first) || tool == first)
            return false;
        else
        {
            auto state = first->mState;
            auto data = first->mPrivate;
            auto& stack = *state.mStack;
            if (stack.mCount != 1)
                return false;

            const auto soul = catalog().mSouls.find(tool->mState.mStack->mSoul);
            if (soul == catalog().mSouls.end() || soul->second <= 0)
                return false;
            if (action == "Recharge")
            {
                const int maximum = request.mAmount > 0 ? request.mAmount : maxCharge(first);
                if (stack.mCharge < 0 || stack.mCharge >= maximum)
                    return false;
                stack.mCharge = std::min(float(maximum), stack.mCharge + soul->second);
            }
            else if (action == "Enchant")
            {
                if (!knowsSpell(bag, request.mSpell) || catalog().mEnchantments.contains(state.mRecord)
                    || !request.mProduct || !request.mEnchantment || mWorld.mDynamicRecords.size() > 4094)
                    return false;
                consume(tool);
                if (!request.mFailed)
                {
                    auto enchantment = prepareRecord(*request.mEnchantment, true);
                    auto draft = *request.mProduct;
                    draft.mFields["EnchantmentId"] = enchantment.mId.substr(7);
                    auto product = prepareRecord(std::move(draft), true, &enchantment);
                    state.mRecord = product.mId;
                    state.mName = product.mName;
                    stack.mCharge = float(soul->second);
                    definitions.push_back(std::move(enchantment));
                    definitions.push_back(std::move(product));
                }
            }
            else
                return false;
            if (action == "Recharge")
                consume(tool);
            ++state.mRevision;
            transaction.mWrites.emplace_back(std::move(state), std::move(data));
        }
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
                {}, std::string(checkString(lua, 6)),
                static_cast<std::uint32_t>(revision), static_cast<int>(price), static_cast<int>(amount) };
            if (request.mAction == "Spellmaking")
                request.mProduct = readDraft(lua, view, 10, "Spells");
            else if (request.mAction == "Enchant" && request.mFirst)
            {
                const auto record = view.world().record(request.mFirst->mState.mRecord);
                if (!record || !record->mDefinition)
                    throw std::invalid_argument("Missing enchantable item record");
                request.mProduct = readDraft(lua, view, 10, record->mDefinition->mType->mCollection);
                request.mEnchantment = readDraft(lua, view, 11, "Enchantments");
            }
            request.mFailed = lua_toboolean(lua, 12) != 0;
            lua_pushboolean(lua, view.world().mInventorySystem->craft(request));
            return 1;
        }

        int charge(lua_State* lua)
        {
            auto& view = bindings(lua);
            lua_pushnumber(lua, view.world().mInventorySystem->maxCharge(checkObject(lua, 1, view)));
            return 1;
        }

        int soulCharge(lua_State* lua)
        {
            auto& view = bindings(lua);
            const auto gem = checkObject(lua, 1, view);
            const auto& souls = view.world().mInventorySystem->catalog().mSouls;
            const auto found = souls.find(gem->mState.mStack->mSoul);
            lua_pushinteger(lua, found == souls.end() ? 0 : found->second);
            return 1;
        }
    }
}
