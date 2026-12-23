#ifndef NUMIDIUM_COMPONENTS_ESMLOADER_ACTORRECORDS_HPP
#define NUMIDIUM_COMPONENTS_ESMLOADER_ACTORRECORDS_HPP

#include <components/esm3/loadclas.hpp>
#include <components/esm3/loadrace.hpp>
#include <components/esm3/loadskil.hpp>
#include <components/luav2/inventory.hpp>

namespace EsmLoader
{
    struct ActorRecords
    {
        struct NpcBase
        {
            bool mMale;
            bool mAutoCalc;
            int mLevel;
        };
        std::map<ESM::RefId, NpcBase> mNpcs;
        std::map<ESM::RefId, ESM::Class> mClasses;
        std::map<ESM::RefId, ESM::Race> mRaces;
        std::map<ESM::RefId, ESM::Skill> mSkills;

        void apply(LuaV2::InventoryCatalog& inventory, bool normaliseRaceSpeed) const;
    };
}

#endif
