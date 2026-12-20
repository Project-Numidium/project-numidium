#include "crafting.hpp"

#include "inventory.hpp"
#include "morrowindrecords.hpp"
#include "recorddraft.hpp"
#include "worldbindings.hpp"

#include <algorithm>
#include <cmath>

namespace LuaV2
{
    using namespace LuaUtil::Binding;
    namespace
    {
        int craft(lua_State* lua);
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
        const auto consume = [&](const ObjectPtr& item) {
            auto state = item->mState;
            if (--state.mStack->mCount == 0)
                transaction.mRemovals.push_back(state.mId);
            else
            {
                ++state.mRevision;
                transaction.mWrites.emplace_back(std::move(state), item->mPrivate);
            }
        };

        const auto& tool = request.mTool;
        const auto& first = request.mFirst;
        const auto& second = request.mSecond;
        const auto action = request.mAction;
        std::vector<ObjectState> definitions;
        if (action == "Spellmaking")
        {
            if (!request.mVendor || !knowsSpell(bag, request.mSpell) || !knowsSpell(bag, request.mOtherSpell)
                || request.mSpell == request.mOtherSpell || !request.mProduct)
                return false;
            auto& spell = definitions.emplace_back(prepareRecord(*request.mProduct, true));
            auto data = bag->mPrivate;
            if (!data.emplace("Spell:" + spell.mId.substr(7), true).second)
                return false;
            transaction.mWrites.emplace_back(bag->mState, std::move(data));
        }
        else if (!usable(tool) || !usable(first) || tool == first)
            return false;
        else if (action == "Alchemy")
        {
            if (tool->mState.mKind != Kind::Apparatus || tool->mState.mStack->mType != 0 || !usable(second)
                || second == tool)
                return false;
            if (!request.mProduct || first->mState.mKind != Kind::Ingredient || second->mState.mKind != Kind::Ingredient
                || first->mState.mRecord == second->mState.mRecord)
                return false;
            consume(first);
            consume(second);
            if (!request.mFailed)
            {
                auto& potion = definitions.emplace_back(prepareRecord(*request.mProduct, true));
                ObjectState result{ .mId = allocateId(),
                    .mKind = Kind::Potion,
                    .mName = potion.mName,
                    .mParent = bag->mState.mId,
                    .mRecord = potion.mId,
                    .mModel = potion.mModel,
                    .mStack = ItemStack{ .mWeight = float(std::get<double>(potion.mAttributes.at("Weight"))) } };
                transaction.mWrites.emplace_back(std::move(result), Attributes{});
            }
        }
        else
        {
            auto state = first->mState;
            auto data = first->mPrivate;
            auto& stack = *state.mStack;
            if (stack.mCount != 1)
                return false;

            if (action == "Repair")
            {
                auto hammer = tool->mState;
                const auto maximum = prototype(state.mRecord).mStack->mCondition;
                if (hammer.mKind != Kind::Repair || hammer.mStack->mCondition <= 0 || stack.mCondition < 0
                    || stack.mCondition >= maximum || request.mAmount <= 0)
                    return false;
                stack.mCondition += std::min(request.mAmount, maximum - stack.mCondition);
                if (--hammer.mStack->mCondition == 0)
                    consume(tool);
                else
                {
                    if (hammer.mStack->mCount > 1)
                    {
                        consume(tool);
                        hammer.mId = allocateId();
                        hammer.mStack->mCount = 1;
                    }
                    ++hammer.mRevision;
                    transaction.mWrites.emplace_back(std::move(hammer), tool->mPrivate);
                }
            }
            else
            {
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
            }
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
            publishRecord(std::move(definition));
        commit(transaction);
        updateLoad(actor->mState.mId);
        return true;
    }

    namespace
    {
        int craft(lua_State* lua)
        {
            auto& view = bindings(lua);
            const auto optional
                = [&](int index) { return lua_isnil(lua, index) ? ObjectPtr{} : checkObject(lua, index, view); };
            const auto revision = checkNumber(lua, 9);
            const auto price = checkNumber(lua, 10);
            const auto amount = checkNumber(lua, 11);
            if (revision < 0 || revision > UINT32_MAX || price < 0 || price > INT32_MAX || amount < 0
                || amount > INT32_MAX)
                throw std::invalid_argument("Invalid crafting transaction");
            CraftRequest request{ checkString(lua, 1), checkObject(lua, 2, view), optional(3), optional(4), optional(5),
                optional(6), std::string(checkString(lua, 7)), std::string(checkString(lua, 8)),
                static_cast<std::uint32_t>(revision), static_cast<int>(price), static_cast<int>(amount) };
            if (request.mAction == "Spellmaking")
                request.mProduct = readDraft(lua, view, 12, "Spells");
            else if (request.mAction == "Alchemy")
                request.mProduct = readDraft(lua, view, 12, "Potions");
            else if (request.mAction == "Enchant" && request.mFirst)
            {
                const auto record = view.world().record(request.mFirst->mState.mRecord);
                if (!record || !record->mDefinition)
                    throw std::invalid_argument("Missing enchantable item record");
                request.mProduct = readDraft(lua, view, 12, record->mDefinition->mType->mCollection);
                request.mEnchantment = readDraft(lua, view, 13, "Enchantments");
            }
            request.mFailed = lua_toboolean(lua, 14) != 0;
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
