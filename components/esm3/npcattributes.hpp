#ifndef NUMIDIUM_ESM_NPCATTRIBUTES_H
#define NUMIDIUM_ESM_NPCATTRIBUTES_H

#include "loadclas.hpp"
#include "loadrace.hpp"
#include "loadskil.hpp"

#include <algorithm>
#include <cmath>

namespace ESM
{
    // Morrowind rounds half values to the nearest even stat.
    inline float roundNpcStat(float value)
    {
        const float base = std::floor(value);
        const float fraction = value - base;
        if (fraction == 0.5f)
            return std::fmod(base, 2.f) == 0.f ? base : base + 1.f;
        return fraction < 0.5f ? base : base + 1.f;
    }

    inline int calculateNpcSkill(const Skill& skill, int level, const Race& race, const Class& npcClass)
    {
        const auto& data = npcClass.mData;
        const auto major = std::count(data.mMajorSkills.begin(), data.mMajorSkills.end(), skill.mId);
        const auto minor = std::count(data.mMinorSkills.begin(), data.mMinorSkills.end(), skill.mId);
        const bool specialized = skill.mData.mSpecialization == data.mSpecialization;
        const auto& bonuses = race.mData.mBonus;
        const auto bonus = std::find_if(bonuses.begin(), bonuses.end(),
            [&](const auto& entry) { return entry.mSkill == skill.mId; });
        const int raceBonus = bonus == bonuses.end() ? 0 : bonus->mBonus;

        const int base = 5 + static_cast<int>(25 * major + 10 * minor) + raceBonus + (specialized ? 5 : 0);
        const float growth = (major || minor ? 1.f : 0.1f) + (specialized ? 0.5f : 0.f);
        return std::min(static_cast<int>(roundNpcStat(base + (level - 1) * growth)), 100);
    }

    // NPCs with the Autocalc flag derive attributes from the final race, class and skill records.
    template <class Skills>
    int calculateNpcAttribute(RefId attribute, bool male, int level, const Race& race, const Class& npcClass,
        const Skills& skills)
    {
        float base = static_cast<float>(race.mData.getAttribute(attribute, male));
        for (RefId favored : npcClass.mData.mAttribute)
            if (favored == attribute)
                base += 10;

        float growth = 0;
        const auto& major = npcClass.mData.mMajorSkills;
        const auto& minor = npcClass.mData.mMinorSkills;
        for (const Skill& skill : skills)
        {
            if (skill.mData.mAttribute != attribute)
                continue;

            if (std::find(major.begin(), major.end(), skill.mId) != major.end())
                growth += 1.f;
            else if (std::find(minor.begin(), minor.end(), skill.mId) != minor.end())
                growth += 0.5f;
            else
                growth += 0.2f;
        }
        return std::min(static_cast<int>(roundNpcStat(base + (level - 1) * growth)), 100);
    }
}

#endif
