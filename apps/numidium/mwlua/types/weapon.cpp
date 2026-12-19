#include "../nativefunction.hpp"
#include "types.hpp"

#include "nativerecord.hpp"

#include <components/esm3/loadweap.hpp>
#include <components/lua/luastate.hpp>
#include <components/lua/util.hpp>
#include <components/misc/finitevalues.hpp>
#include <components/misc/resourcehelpers.hpp>
#include <components/resource/resourcesystem.hpp>

#include "apps/numidium/mwbase/environment.hpp"

namespace
{
    // Populates a weapon struct from a Lua table.
    ESM::Weapon tableToWeapon(lua_State* lua, int index)
    {
        const MWLua::Types::DraftTable rec(lua, index);
        auto weapon = rec.fromTemplate<ESM::Weapon, false>();

        rec.assign("name", weapon.mName);
        rec.model(weapon.mModel);
        rec.assign("icon", weapon.mIcon);
        rec.assign("enchant", weapon.mEnchant);
        rec.assign("mwscript", weapon.mScript);
        rec.flag("isMagical", weapon.mData.mFlags, ESM::Weapon::Magical);
        rec.flag("isSilver", weapon.mData.mFlags, ESM::Weapon::Silver);

        if (const auto type = rec.get<int>("type"))
        {
            const int weaponType = *type;
            ESM::RefId weaponTypeId = ESM::Weapon::indexToRefId(weaponType);
            if (weaponTypeId.empty())
                throw std::runtime_error("Invalid Weapon Type provided: " + std::to_string(weaponType));
            weapon.mData.mType = weaponTypeId;
        }
        rec.assign("weight", weapon.mData.mWeight);
        rec.assign("value", weapon.mData.mValue);
        rec.assign("health", weapon.mData.mHealth);
        rec.assign("speed", weapon.mData.mSpeed);
        rec.assign("reach", weapon.mData.mReach);
        if (const auto value = rec.get<float>("enchantCapacity"))
            weapon.mData.mEnchant = static_cast<uint16_t>(std::round(*value * 10));
        rec.assign("chopMinDamage", weapon.mData.mChop[0]);
        rec.assign("chopMaxDamage", weapon.mData.mChop[1]);
        rec.assign("slashMinDamage", weapon.mData.mSlash[0]);
        rec.assign("slashMaxDamage", weapon.mData.mSlash[1]);
        rec.assign("thrustMinDamage", weapon.mData.mThrust[0]);
        rec.assign("thrustMaxDamage", weapon.mData.mThrust[1]);

        return weapon;
    }
}

namespace MWLua
{
    void addWeaponBindings(lua_State* lua, const Context&)
    {
        const auto typeIndex = [](ESM::RefId id) { return ESM::Weapon::refIdToIndex(id); };
        Native::constants<int>(lua, "TYPE",
            {
                { "ShortBladeOneHand", typeIndex(ESM::WeaponType::ShortBladeOneHand) },
                { "LongBladeOneHand", typeIndex(ESM::WeaponType::LongBladeOneHand) },
                { "LongBladeTwoHand", typeIndex(ESM::WeaponType::LongBladeTwoHand) },
                { "BluntOneHand", typeIndex(ESM::WeaponType::BluntOneHand) },
                { "BluntTwoClose", typeIndex(ESM::WeaponType::BluntTwoClose) },
                { "BluntTwoWide", typeIndex(ESM::WeaponType::BluntTwoWide) },
                { "SpearTwoWide", typeIndex(ESM::WeaponType::SpearTwoWide) },
                { "AxeOneHand", typeIndex(ESM::WeaponType::AxeOneHand) },
                { "AxeTwoHand", typeIndex(ESM::WeaponType::AxeTwoHand) },
                { "MarksmanBow", typeIndex(ESM::WeaponType::MarksmanBow) },
                { "MarksmanCrossbow", typeIndex(ESM::WeaponType::MarksmanCrossbow) },
                { "MarksmanThrown", typeIndex(ESM::WeaponType::MarksmanThrown) },
                { "Arrow", typeIndex(ESM::WeaponType::Arrow) },
                { "Bolt", typeIndex(ESM::WeaponType::Bolt) },
            });

        addRecordFunctionBinding<ESM::Weapon>(lua);
        Types::addDraftFunction<tableToWeapon>(lua);

        Types::RecordFields<ESM::Weapon, false> record(lua, "ESM3_Weapon");
        record.idProperty(true);
        record.property<[](const ESM::Weapon& rec) -> std::string { return rec.mName; }>("name");
        record.model();
        record.icon();
        record.property<[](const ESM::Weapon& rec) -> ESM::RefId { return rec.mEnchant; }>("enchant");
        record.property<[](const ESM::Weapon& rec) -> ESM::RefId { return rec.mScript; }>("mwscript");
        record.property<[](const ESM::Weapon& rec) -> bool { return rec.mData.mFlags & ESM::Weapon::Magical; }>(
            "isMagical");
        record.property<[](const ESM::Weapon& rec) -> bool { return rec.mData.mFlags & ESM::Weapon::Silver; }>(
            "isSilver");
        record.property<[](const ESM::Weapon& rec) -> float { return rec.mData.mWeight; }>("weight");
        record.property<[](const ESM::Weapon& rec) -> int { return rec.mData.mValue; }>("value");
        record.property<[](const ESM::Weapon& rec) -> int { return ESM::Weapon::refIdToIndex(rec.mData.mType); }>(
            "type");
        record.property<[](const ESM::Weapon& rec) -> int { return rec.mData.mHealth; }>("health");
        record.property<[](const ESM::Weapon& rec) -> float { return rec.mData.mSpeed; }>("speed");
        record.property<[](const ESM::Weapon& rec) -> float { return rec.mData.mReach; }>("reach");
        record.property<[](const ESM::Weapon& rec) -> float { return rec.mData.mEnchant * 0.1f; }>("enchantCapacity");
        record.property<[](const ESM::Weapon& rec) -> int { return rec.mData.mChop[0]; }>("chopMinDamage");
        record.property<[](const ESM::Weapon& rec) -> int { return rec.mData.mChop[1]; }>("chopMaxDamage");
        record.property<[](const ESM::Weapon& rec) -> int { return rec.mData.mSlash[0]; }>("slashMinDamage");
        record.property<[](const ESM::Weapon& rec) -> int { return rec.mData.mSlash[1]; }>("slashMaxDamage");
        record.property<[](const ESM::Weapon& rec) -> int { return rec.mData.mThrust[0]; }>("thrustMinDamage");
        record.property<[](const ESM::Weapon& rec) -> int { return rec.mData.mThrust[1]; }>("thrustMaxDamage");
        record.finish();
    }

}
