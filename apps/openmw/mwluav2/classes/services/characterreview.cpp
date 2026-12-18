#include "characterreview.hpp"

#include "../../../mwmechanics/autocalcspell.hpp"
#include "../../../mwworld/esmstore.hpp"

#include <components/esm/attr.hpp>
#include <components/esm3/loadbsgn.hpp>
#include <components/esm3/loadclas.hpp>
#include <components/esm3/loadgmst.hpp>
#include <components/esm3/loadmgef.hpp>
#include <components/esm3/loadnpc.hpp>
#include <components/esm3/loadrace.hpp>
#include <components/esm3/loadskil.hpp>
#include <components/esm3/loadspel.hpp>
#include <components/lua/binding.hpp>

#include <algorithm>
#include <cmath>

namespace LuaV2
{
    namespace
    {
        using namespace LuaUtil::Binding;

        template <class T>
        T field(const Attributes& data, std::string_view key, T fallback = {})
        {
            const auto it = data.find(key);
            if (it != data.end())
                if (const auto* value = std::get_if<T>(&it->second))
                    return *value;
            return fallback;
        }

        void setText(lua_State* lua, const char* key, std::string_view value)
        {
            pushString(lua, value);
            lua_setfield(lua, -2, key);
        }

        void setNumber(lua_State* lua, const char* key, float value)
        {
            lua_pushinteger(lua, static_cast<int>(value));
            lua_setfield(lua, -2, key);
        }

        void pushClass(lua_State* lua, const MWWorld::ESMStore& store, const Attributes& data, const ESM::NPC& player)
        {
            const auto custom = field<bool>(data, "Custom");
            const auto id = field<std::string>(data, "Class", player.mClass.serializeText());
            const auto* record = custom ? nullptr : store.get<ESM::Class>().search(ESM::RefId::stringRefId(id));
            setText(lua, "Class", record ? record->mName : id);
            setText(lua, "ClassDescription", record ? record->mDescription : field<std::string>(data, "Description"));
            const int spec = record ? record->mData.mSpecialization : static_cast<int>(field<double>(data, "Specialization"));
            if (spec >= 0 && spec < 3)
                setText(lua, "Specialization", ESM::Class::specializationIndexToLuaId[spec]);

            for (bool major : { true, false })
            {
                lua_newtable(lua);
                for (int i = 0; i < 5; ++i)
                {
                    const auto key = (major ? "Major" : "Minor") + std::to_string(i);
                    const auto skill = record ? record->mData.getSkill(i, major).getRefIdString()
                                              : field<std::string>(data, key);
                    if (skill.empty())
                        continue;
                    pushString(lua, skill);
                    lua_rawseti(lua, -2, i + 1);
                }
                lua_setfield(lua, -2, major ? "MajorSkills" : "MinorSkills");
            }
        }

        struct StartingStats
        {
            std::map<ESM::RefId, MWMechanics::AttributeValue> mAttributes;
            std::map<ESM::RefId, MWMechanics::SkillValue> mSkills;
            float mMagickaMultiplier;
            float mHealthBonus = 0;
            float mMagickaBonus = 0;
            float mFatigueBonus = 0;

            StartingStats(const MWWorld::ESMStore& store, const Attributes& data, const ESM::NPC& player)
                : mMagickaMultiplier(store.get<ESM::GameSetting>().find("fPCbaseMagickaMult")->mValue.getFloat())
            {
                for (const auto& [id, value] : player.mNpdt.mAttributes)
                    mAttributes[id].setBase(static_cast<float>(field<double>(data, id.getRefIdString(), value)));
                for (const auto& [id, value] : player.mNpdt.mSkills)
                    mSkills[id].setBase(static_cast<float>(field<double>(data, id.getRefIdString(), value)));
            }

            void applyAbility(const ESM::Spell& spell)
            {
                using Effect = ESM::MagicEffect;
                for (const auto& entry : spell.mEffects.mList)
                {
                    const auto& effect = entry.mData;
                    const auto& id = effect.mEffectID;
                    const float amount = static_cast<float>(effect.mMagnMin);
                    if (id == Effect::FortifyMaximumMagicka)
                        mMagickaMultiplier += amount * 0.1f;
                    else if (id == Effect::FortifyHealth || id == Effect::DrainHealth)
                        mHealthBonus += id == Effect::FortifyHealth ? amount : -amount;
                    else if (id == Effect::FortifyMagicka || id == Effect::DrainMagicka)
                        mMagickaBonus += id == Effect::FortifyMagicka ? amount : -amount;
                    else if (id == Effect::FortifyFatigue || id == Effect::DrainFatigue)
                        mFatigueBonus += id == Effect::FortifyFatigue ? amount : -amount;
                    else if ((id == Effect::FortifyAttribute || id == Effect::DrainAttribute)
                        && mAttributes.contains(effect.mAttribute))
                    {
                        auto& stat = mAttributes.at(effect.mAttribute);
                        stat.setModifier(stat.getModifier() + (id == Effect::FortifyAttribute ? amount : -amount));
                    }
                    else if ((id == Effect::FortifySkill || id == Effect::DrainSkill) && mSkills.contains(effect.mSkill))
                    {
                        auto& stat = mSkills.at(effect.mSkill);
                        stat.setModifier(stat.getModifier() + (id == Effect::FortifySkill ? amount : -amount));
                    }
                }
            }

            void push(lua_State* lua) const
            {
                using A = ESM::Attribute;
                const auto& strength = mAttributes.at(A::Strength);
                const auto& endurance = mAttributes.at(A::Endurance);
                const auto health = std::floor((strength.getBase() + endurance.getBase()) * 0.5f);
                const auto magicka = mAttributes.at(A::Intelligence).getModified() * mMagickaMultiplier;
                const auto fatigue = strength.getModified() + endurance.getModified()
                    + mAttributes.at(A::Agility).getModified() + mAttributes.at(A::Willpower).getModified();

                setNumber(lua, "Health", std::max(0.f, health + mHealthBonus));
                setNumber(lua, "Magicka", std::max(0.f, magicka + mMagickaBonus));
                setNumber(lua, "Fatigue", std::max(0.f, fatigue + mFatigueBonus));
                for (bool base : { true, false })
                {
                    lua_newtable(lua);
                    for (const auto& [id, stat] : mAttributes)
                        setNumber(lua, id.getRefIdString().c_str(), base ? stat.getBase() : stat.getModified());
                    for (const auto& [id, stat] : mSkills)
                        setNumber(lua, id.getRefIdString().c_str(), base ? stat.getBase() : stat.getModified());
                    lua_setfield(lua, -2, base ? "BaseValues" : "Values");
                }
            }
        };
    }

    std::vector<ESM::RefId> pushCharacterReview(lua_State* lua, const MWWorld::ESMStore& store, const Attributes& data)
    {
        const auto& player = *store.get<ESM::NPC>().find(ESM::RefId::stringRefId("player"));
        const auto raceId = field<std::string>(data, "Race", player.mRace.serializeText());
        const auto signId = field<std::string>(data, "BirthSign");
        const auto* race = store.get<ESM::Race>().search(ESM::RefId::stringRefId(raceId));
        const auto* sign = store.get<ESM::BirthSign>().search(ESM::RefId::stringRefId(signId));

        lua_newtable(lua);
        setText(lua, "Name", field<std::string>(data, "Name", player.mName));
        setText(lua, "Race", race ? race->mName : raceId);
        setText(lua, "RaceDescription", race ? race->mDescription : "");
        setText(lua, "BirthSignId", signId);
        pushClass(lua, store, data, player);

        StartingStats stats(store, data, player);
        std::vector<ESM::RefId> spells;
        const auto addPowers = [&](const auto& record) {
            for (const auto& id : record.mPowers.mList)
            {
                const auto* spell = store.get<ESM::Spell>().search(id);
                if (!spell || std::ranges::find(spells, id) != spells.end())
                    continue;
                if (spell->mData.mType == ESM::Spell::ST_Ability)
                    stats.applyAbility(*spell);
                spells.push_back(id);
            }
        };
        if (race)
            addPowers(*race);
        if (sign)
            addPowers(*sign);

        stats.push(lua);
        auto starting = MWMechanics::autoCalcPlayerSpells(stats.mSkills, stats.mAttributes, race);
        for (const auto& id : spells)
            if (std::ranges::find(starting, id) == starting.end())
                starting.push_back(id);
        return starting;
    }
}
