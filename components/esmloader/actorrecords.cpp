#include "actorrecords.hpp"

#include <components/esm3/npcattributes.hpp>
#include <components/misc/strings/algorithm.hpp>

#include <ranges>

namespace EsmLoader
{
    void ActorRecords::apply(LuaV2::InventoryCatalog& inventory, bool normaliseRaceSpeed) const
    {
        // Use the final skill records for both character progression and NPC autocalculation.
        for (const auto& [id, skill] : mSkills)
        {
            const auto& key = id.getRefIdString();
            inventory.mSkillUse[key] = skill.mData.mUseValue[0];
            inventory.mSkillUse["Specialization:" + key] = skill.mData.mSpecialization;
            inventory.mGoverningAttributes[key] = skill.mData.mAttribute.getRefIdString();
        }
        for (const auto& [id, race] : mRaces)
        {
            auto& stats = inventory.mCombatStats["race:" + Misc::StringUtils::lowerCase(id.serializeText())];
            for (ESM::RefId attribute : race.mData.mAttributeValues | std::views::keys)
            {
                stats["Male" + attribute.getRefIdString()] = double(race.mData.getAttribute(attribute, true));
                stats["Female" + attribute.getRefIdString()] = double(race.mData.getAttribute(attribute, false));
            }
            for (const auto& bonus : race.mData.mBonus)
                if (!bonus.mSkill.empty())
                    stats[bonus.mSkill.getRefIdString()] = double(bonus.mBonus);
        }

        // Later plugins can override classes, skills and races independently of the NPC.
        for (const auto& [id, npc] : mNpcs)
        {
            const auto key = "record:" + id.serializeText();
            auto& actor = *inventory.mRecords.at(key).mMorrowind;
            const auto npcClass = mClasses.find(ESM::RefId::stringRefId(actor.mClass));
            if (npc.mAutoCalc)
                actor.mServices = npcClass == mClasses.end() ? 0 : npcClass->second.mData.mServices;

            const auto race = mRaces.find(ESM::RefId::stringRefId(actor.mRace));
            if (race == mRaces.end())
                continue;

            const auto& data = race->second.mData;
            if (!normaliseRaceSpeed)
                inventory.mCombatStats[key]["RaceWeight"]
                    = double(npc.mMale ? data.mMaleWeight : data.mFemaleWeight);
            if (!npc.mAutoCalc || npcClass == mClasses.end())
                continue;

            auto& stats = inventory.mActors.at(key);
            for (const auto& [skillId, skill] : mSkills)
                stats.mSkills[skillId.getRefIdString()]
                    = ESM::calculateNpcSkill(skill, npc.mLevel, race->second, npcClass->second);

            auto& attributes = stats.mAttributes;
            for (ESM::RefId attribute : data.mAttributeValues | std::views::keys)
                attributes[attribute.getRefIdString()] = ESM::calculateNpcAttribute(
                    attribute, npc.mMale, npc.mLevel, race->second, npcClass->second, mSkills | std::views::values);
        }
    }
}
