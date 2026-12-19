#include "inventory.hpp"
#include <components/mwscript/catalog.hpp>

#include <components/esm3/loadalch.hpp>
#include <components/esm3/loadappa.hpp>
#include <components/esm3/loadarmo.hpp>
#include <components/esm3/loadbook.hpp>
#include <components/esm3/loadclot.hpp>
#include <components/esm3/loadcont.hpp>
#include <components/esm3/loadcrea.hpp>
#include <components/esm3/loadench.hpp>
#include <components/esm3/loadingr.hpp>
#include <components/esm3/loadlevlist.hpp>
#include <components/esm3/loadligh.hpp>
#include <components/esm3/loadlock.hpp>
#include <components/esm3/loadmisc.hpp>
#include <components/esm3/loadmgef.hpp>
#include <components/esm3/loadnpc.hpp>
#include <components/esm3/loadprob.hpp>
#include <components/esm3/loadrepa.hpp>
#include <components/esm3/loadspel.hpp>
#include <components/esm3/loadweap.hpp>

#include <cmath>
#include <components/esm3/loadland.hpp>
#include <type_traits>

namespace EsmLoader
{
    using namespace LuaV2;
    namespace
    {
        // Effect IDs, schools and stats are also keys in Luau gameplay tables.
        // serializeText folds case, which would make RestoreHealth a different key.
        std::string magicKey(const ESM::RefId& value)
        {
            return value.empty() ? std::string{} : value.getRefIdString();
        }

        std::string id(const ESM::RefId& value)
        {
            return value.empty() ? std::string{} : value.serializeText();
        }

        MagicSource readMagic(const ESM::EffectList& list, int type = 0, int cost = 0)
        {
            MagicSource result{ type, cost };
            for (const auto& entry : list.mList)
            {
                const auto& data = entry.mData;
                result.mEffects.push_back({ magicKey(data.mEffectID), magicKey(data.mAttribute.empty() ? data.mSkill : data.mAttribute),
                    data.mRange, data.mArea, data.mDuration, data.mMagnMin, data.mMagnMax });
            }
            return result;
        }

        template <class T>
        void addHolder(InventoryCatalog& catalog, const T& record, bool deleted, Kind kind)
        {
            const auto key = "record:" + id(record.mId);
            catalog.mContents.erase(key);
            catalog.mActors.erase(key);
            catalog.mCombatStats.erase(key);
            catalog.mSouls.erase(id(record.mId));
            catalog.mRecords.erase(key);
            if (deleted)
                return;
            ObjectState state{
                .mKind = kind, .mName = record.mName, .mRecord = key, .mModel = std::string(record.mModel.getOriginal())
            };
            state.mAttributes["Respawns"] = bool(record.mFlags & T::Respawn);
            state.mAttributes["Scripted"] = !record.mScript.empty();
            if constexpr (std::is_same_v<T, ESM::Creature>)
                if (record.mFlags & ESM::Creature::Flies)
                    state.mAttributes["Flying"] = true;
            if constexpr (std::is_same_v<T, ESM::Container>)
            {
                state.mCapacity = record.mWeight;
                state.mAttributes["Organic"] = bool(record.mFlags & T::Organic);
            }
            else
            {
                auto& stats = catalog.mCombatStats[key];
                stats["Hello"] = double(record.mAiData.mHello);
                stats["Flee"] = double(record.mAiData.mFlee);
                stats["Fight"] = double(record.mAiData.mFight);
                stats["Alarm"] = double(record.mAiData.mAlarm);
                auto& merchant = catalog.mActors[key];
                auto& actor = state.mMorrowind.emplace();
                for (const auto& spell : record.mSpells.mList)
                    merchant.mSpells.insert(id(spell));
                if (!record.mAiPackage.mList.empty())
                {
                    const auto& package = record.mAiPackage.mList.front();
                    if (package.mType == ESM::AI_Wander)
                    {
                        state.mAttributes["Package"] = std::string("Wander");
                        state.mAttributes["Radius"] = double(package.mWander.mDistance);
                    }
                    else if (package.mType == ESM::AI_Travel)
                    {
                        state.mAttributes["Package"] = std::string("Travel");
                        state.mAttributes["GoalX"] = double(package.mTravel.mX);
                        state.mAttributes["GoalY"] = double(package.mTravel.mY);
                        state.mAttributes["GoalZ"] = double(package.mTravel.mZ);
                    }
                    else if (package.mType == ESM::AI_Follow || package.mType == ESM::AI_Escort)
                    {
                        state.mAttributes["Package"] = std::string(package.mType == ESM::AI_Follow ? "Follow" : "Escort");
                        state.mAttributes["Target"] = std::string(package.mTarget.mId.toStringView());
                        state.mAttributes["GoalX"] = double(package.mTarget.mX);
                        state.mAttributes["GoalY"] = double(package.mTarget.mY);
                        state.mAttributes["GoalZ"] = double(package.mTarget.mZ);
                    }
                }
                actor.mServices = record.mAiData.mServices;
                actor.mOffersTravel = !record.getTransport().empty();
                for (const auto& dest : record.getTransport())
                {
                    const auto& pos = dest.mPos;
                    const auto cell = dest.mCellName.empty()
                        ? ESM::RefId::esm3ExteriorCell(static_cast<int>(std::floor(pos.pos[0] / ESM::Land::REAL_SIZE)),
                            static_cast<int>(std::floor(pos.pos[1] / ESM::Land::REAL_SIZE))).serializeText()
                        : dest.mCellName;
                    merchant.mTravel.push_back({ cell, { pos.pos[0], pos.pos[1], pos.pos[2] }, pos.rot[2] });
                }
                if constexpr (std::is_same_v<T, ESM::NPC>)
                {
                    state.mAttributes["Dead"] = record.mNpdtType == ESM::NPC::NPC_DEFAULT && record.mNpdt.mHealth == 0;
                    stats["Female"] = !record.isMale();
                    stats["Level"] = double(record.mNpdt.mLevel);
                    if (record.mNpdtType == ESM::NPC::NPC_DEFAULT)
                    {
                        stats["MaxHealth"] = double(record.mNpdt.mHealth);
                        stats["MaxMagicka"] = double(record.mNpdt.mMana);
                        stats["MaxFatigue"] = double(record.mNpdt.mFatigue);
                    }
                    merchant.mGold = std::max(0, record.mNpdt.mGold);
                    for (const auto& [skill, value] : record.mNpdt.mSkills)
                        merchant.mSkills[skill.getRefIdString()] = value;
                    for (const auto& [attribute, value] : record.mNpdt.mAttributes)
                        merchant.mAttributes[attribute.getRefIdString()] = value;
                    actor.mFaction = id(record.mFaction);
                    actor.mClass = id(record.mClass);
                    actor.mRace = id(record.mRace);
                    actor.mFactionRank = record.getFactionRank();
                    actor.mBaseDisposition = record.mNpdt.mDisposition;
                }
                else
                {
                    stats["Level"] = double(record.mData.mLevel);
                    stats["MaxHealth"] = double(record.mData.mHealth);
                    stats["MaxMagicka"] = double(record.mData.mMana);
                    stats["MaxFatigue"] = double(record.mData.mFatigue);
                    stats["Combat"] = double(record.mData.mCombat);
                    stats["Sneak"] = double(record.mData.mStealth);
                    stats["Min"] = double(record.mData.mAttack[0]);
                    stats["Max"] = double(record.mData.mAttack[1]);
                    stats["Bipedal"] = (record.mFlags & ESM::Creature::Bipedal) != 0;
                    stats["Attack2Min"] = double(record.mData.mAttack[2]);
                    stats["Attack2Max"] = double(record.mData.mAttack[3]);
                    stats["Attack3Min"] = double(record.mData.mAttack[4]);
                    stats["Attack3Max"] = double(record.mData.mAttack[5]);
                    for (const auto& [attribute, value] : record.mData.mAttributes)
                        merchant.mAttributes[attribute.getRefIdString()] = value;
                    catalog.mSouls[id(record.mId)] = record.mData.mSoul;
                    merchant.mGold = std::max(0, record.mData.mGold);
                    state.mAttributes["Dead"] = record.mData.mHealth <= 0;
                }
                for (const auto& entry : record.mInventory.mList)
                    if (entry.mCount < 0)
                        merchant.mRestock["record:" + id(entry.mItem)]
                            = static_cast<unsigned>(-std::int64_t(entry.mCount));
            }
            catalog.mRecords.emplace(key, std::move(state));
            auto& list = catalog.mContents[key];
            for (const auto& entry : record.mInventory.mList)
                if (entry.mCount)
                    list.mEntries.push_back({ "record:" + id(entry.mItem),
                        static_cast<std::uint32_t>(std::abs(std::int64_t(entry.mCount))) });
        }

        template <class T>
        bool readItem(InventoryCatalog& catalog, ESM::ESMReader& reader, Kind kind, MWScriptServer::Catalog& scripts)
        {
            bool deleted = false;
            T record;
            record.load(reader, deleted);
            if (!deleted)
                scripts.mRecords.insert(id(record.mId));
            const auto key = "record:" + id(record.mId);
            catalog.mRecords.erase(key);
            catalog.mEnchantments.erase(key);
            catalog.mCombatStats.erase(key);
            catalog.mMagic.erase(key);
            if constexpr (std::is_same_v<T, ESM::Light>)
                if (!(record.mData.mFlags & T::Carry))
                    return true;
            if (deleted || !std::isfinite(record.mData.mWeight) || record.mData.mWeight < 0)
                return true;
            ObjectState state{
                .mKind = kind, .mName = record.mName, .mRecord = key, .mModel = std::string(record.mModel.getOriginal())
            };
            if constexpr (requires { record.mData.mValue; })
                catalog.mValues[key] = record.mData.mValue;
            if constexpr (requires { record.mEnchant; })
                if (!record.mEnchant.empty())
                    catalog.mEnchantments[key] = id(record.mEnchant);
            if constexpr (std::is_same_v<T, ESM::Weapon>)
            {
                const auto& data = record.mData;
                catalog.mCombatStats[key] = { { "Min", double(data.mChop[0]) }, { "Max", double(data.mChop[1]) },
                    { "SlashMin", double(data.mSlash[0]) }, { "SlashMax", double(data.mSlash[1]) },
                    { "ThrustMin", double(data.mThrust[0]) }, { "ThrustMax", double(data.mThrust[1]) },
                    { "Speed", double(data.mSpeed) }, { "Reach", double(data.mReach) },
                    { "Type", double(ESM::Weapon::refIdToIndex(data.mType)) }, { "Condition", double(data.mHealth) } };
            }
            if constexpr (std::is_same_v<T, ESM::Armor>)
                catalog.mCombatStats[key] = { { "Armor", double(record.mData.mArmor) },
                    { "Condition", double(record.mData.mHealth) } };
            if constexpr (std::is_same_v<T, ESM::Ingredient>)
            {
                const auto& data = record.mData;
                if (!data.mEffectID[0].empty())
                    catalog.mMagic[key].mEffects.push_back({ magicKey(data.mEffectID[0]),
                        magicKey(data.mAttributes[0].empty() ? data.mSkills[0] : data.mAttributes[0]), 0, 0, 1, 1, 1 });
            }
            if constexpr (std::is_same_v<T, ESM::Potion>)
                catalog.mMagic[key] = readMagic(record.mEffects);
            auto& stack = state.mStack.emplace();
            stack.mWeight = record.mData.mWeight;
            stack.mScript = id(record.mScript);
            if constexpr (requires { record.mData.mHealth; })
                stack.mCondition = record.mData.mHealth;
            if constexpr (requires { record.mData.mUses; })
                stack.mCondition = record.mData.mUses;
            if constexpr (std::is_same_v<T, ESM::Weapon>)
                stack.mType = ESM::Weapon::refIdToIndex(record.mData.mType);
            else if constexpr (requires { record.mData.mType; })
                stack.mType = record.mData.mType;
            catalog.mRecords.emplace(key, std::move(state));
            return true;
        }
    }

    void readContainer(InventoryCatalog& catalog, const ESM::Container& record, bool deleted)
    {
        addHolder(catalog, record, deleted, Kind::Container);
    }

    void readNpc(InventoryCatalog& catalog, const ESM::NPC& record, bool deleted)
    {
        addHolder(catalog, record, deleted, Kind::NPC);
    }

    bool readInventoryRecord(InventoryCatalog& catalog, ESM::ESMReader& reader, ESM::NAME name, MWScriptServer::Catalog& scripts)
    {
        if (name == "ARMO")
            return readItem<ESM::Armor>(catalog, reader, Kind::Armor, scripts);
        if (name == "WEAP")
            return readItem<ESM::Weapon>(catalog, reader, Kind::Weapon, scripts);
        if (name == "BOOK")
            return readItem<ESM::Book>(catalog, reader, Kind::Book, scripts);
        if (name == "INGR")
            return readItem<ESM::Ingredient>(catalog, reader, Kind::Ingredient, scripts);
        if (name == "ALCH")
            return readItem<ESM::Potion>(catalog, reader, Kind::Potion, scripts);
        if (name == "APPA")
            return readItem<ESM::Apparatus>(catalog, reader, Kind::Apparatus, scripts);
        if (name == "CLOT")
            return readItem<ESM::Clothing>(catalog, reader, Kind::Clothing, scripts);
        if (name == "LIGH")
            return readItem<ESM::Light>(catalog, reader, Kind::Light, scripts);
        if (name == "LOCK")
            return readItem<ESM::Lockpick>(catalog, reader, Kind::Lockpick, scripts);
        if (name == "MISC")
            return readItem<ESM::Miscellaneous>(catalog, reader, Kind::Miscellaneous, scripts);
        if (name == "PROB")
            return readItem<ESM::Probe>(catalog, reader, Kind::Probe, scripts);
        if (name == "REPA")
            return readItem<ESM::Repair>(catalog, reader, Kind::Repair, scripts);

        bool deleted = false;
        if (name == "MGEF")
        {
            ESM::MagicEffect record;
            record.load(reader, deleted);
            const auto key = magicKey(record.mId);
            catalog.mEffects.erase(key);
            if (!deleted)
                catalog.mEffects[key] = { { "Harmful", bool(record.mData.mFlags & ESM::MagicEffect::Harmful) },
                    { "Unreflectable", bool(record.mData.mFlags & ESM::MagicEffect::Unreflectable) },
                    { "School", magicKey(record.mData.mSchool) },
                    { "Resistance", magicKey(ESM::MagicEffect::getResistanceEffect(record.mId)) },
                    { "Weakness", magicKey(ESM::MagicEffect::getWeaknessEffect(record.mId)) } };
            return true;
        }
        if (name == "ENCH")
        {
            ESM::Enchantment enchantment;
            enchantment.load(reader, deleted);
            const auto key = id(enchantment.mId);
            catalog.mEnchantmentCharges.erase(key);
            catalog.mMagic.erase("enchantment:" + key);
            if (!deleted)
                catalog.mMagic["enchantment:" + key] = readMagic(enchantment.mEffects, enchantment.mData.mType,
                    enchantment.mData.mCost);
            if (!deleted)
                catalog.mEnchantmentCharges[key] = enchantment.mData.mCharge;
            return true;
        }
        if (name == "SPEL")
        {
            ESM::Spell spell;
            spell.load(reader, deleted);
            const auto key = id(spell.mId);
            catalog.mSpells.erase(key);
            catalog.mMagic.erase("spell:" + key);
            if (!deleted)
                catalog.mMagic["spell:" + key] = readMagic(spell.mEffects, spell.mData.mType, spell.mData.mCost);
            if (!deleted && spell.mData.mType == ESM::Spell::ST_Spell && !spell.mName.empty() && spell.mData.mCost >= 0)
                catalog.mSpells.emplace(key, SpellOffer{ spell.mName, spell.mData.mCost });
            return true;
        }
        if (name == "CREA")
        {
            ESM::Creature record;
            record.load(reader, deleted);
            if (deleted || record.mScript.empty())
                scripts.mAttachments.erase(id(record.mId));
            else
                scripts.mAttachments[id(record.mId)] = id(record.mScript);
            addHolder(catalog, record, deleted, Kind::Creature);
            return true;
        }
        if (name == "LEVC")
        {
            ESM::CreatureLevList record;
            record.load(reader, deleted);
            const auto key = "record:" + id(record.mId);
            catalog.mRecords.erase(key);
            catalog.mContents.erase(key);
            if (!deleted)
            {
                catalog.mRecords[key] = { .mKind = Kind::Activator, .mRecord = key,
                    .mAttributes = { { "SpawnList", true } } };
                auto& list = catalog.mContents[key];
                list.mLeveled = true;
                list.mAllLevels = record.mFlags & ESM::CreatureLevList::AllLevels;
                list.mChanceNone = record.mChanceNone;
                for (const auto& entry : record.mList)
                    list.mEntries.push_back({ "record:" + id(entry.mId), 1, entry.mLevel });
            }
            return true;
        }
        if (name != "LEVI")
            return false;
        ESM::ItemLevList record;
        record.load(reader, deleted);
        const auto key = "record:" + id(record.mId);
        catalog.mContents.erase(key);
        if (!deleted)
        {
            auto& list = catalog.mContents[key];
            list.mLeveled = true;
            list.mEach = record.mFlags & ESM::ItemLevList::Each;
            list.mAllLevels = record.mFlags & ESM::ItemLevList::AllLevels;
            list.mChanceNone = record.mChanceNone;
            for (const auto& entry : record.mList)
                list.mEntries.push_back({ "record:" + id(entry.mId), 1, entry.mLevel });
        }
        return true;
    }

    void placeInventoryObject(const InventoryCatalog& catalog,
        std::vector<ObjectState>& objects, const ESM::CellRef& ref, const std::string& cell)
    {
        auto it = catalog.mRecords.find("record:" + id(ref.mRefID));
        if (it == catalog.mRecords.end() || ref.mCount <= 0)
            return;
        auto state = it->second;
        state.mNetworkId = ref.mRefNum.toUint32();
        if (!ref.mFaction.empty())
            state.mAttributes["OwnerRank"] = double(ref.mFactionRank);
        if (!ref.mGlobalVariable.empty())
            state.mAttributes["OwnerGlobal"] = ref.mGlobalVariable;
        if ((state.mKind == LuaV2::Kind::NPC || state.mKind == LuaV2::Kind::Creature) && ref.mScale != 1.f)
            state.mAttributes["Scale"] = double(ref.mScale);
        state.mId = std::to_string(state.mNetworkId);
        state.mParent = "cell:" + cell;
        state.mPosition = { ref.mPos.pos[0], ref.mPos.pos[1], ref.mPos.pos[2] };
        state.mRotation = { ref.mPos.rot[0], ref.mPos.rot[1], ref.mPos.rot[2] };
        if (state.mStack)
        {
            auto& stack = *state.mStack;
            stack.mCount = ref.mCount;
            // Placed piles keep their model, but enter inventories as individual coins.
            if ((state.mRecord == "record:gold_005" || state.mRecord == "record:gold_010"
                    || state.mRecord == "record:gold_025" || state.mRecord == "record:gold_100")
                && catalog.mRecords.contains("record:gold_001"))
            {
                const auto amount = catalog.mValues.find(state.mRecord);
                state.mRecord = "record:gold_001";
                if (ref.mCount == 1 && amount != catalog.mValues.end() && amount->second > 0)
                    stack.mCount = amount->second;
            }
            stack.mOwner = id(ref.mOwner);
            stack.mFaction = id(ref.mFaction);
            stack.mSoul = id(ref.mSoul);
            stack.mCharge = ref.mEnchantmentCharge;
            if (ref.mChargeInt >= 0 && state.mKind != Kind::Light)
                stack.mCondition = ref.mChargeInt;
        }
        else
        {
            state.mAttributes["Locked"] = ref.mIsLocked;
            if (ref.mLockLevel != 0)
                state.mAttributes["LockLevel"] = double(ref.mLockLevel);
            state.mAttributes["Trapped"] = !ref.mTrap.empty();
            state.mAttributes["Owner"] = id(ref.mOwner);
            state.mAttributes["Faction"] = id(ref.mFaction);
        }
        objects.push_back(std::move(state));
    }
}
