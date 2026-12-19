#include "../nativefunction.hpp"
#include "types.hpp"

#include "nativerecord.hpp"

#include <components/esm3/loadarmo.hpp>
#include <components/lua/luastate.hpp>
#include <components/lua/util.hpp>
#include <components/misc/finitevalues.hpp>
#include <components/misc/resourcehelpers.hpp>
#include <components/resource/resourcesystem.hpp>

#include "apps/numidium/mwbase/environment.hpp"

namespace
{
    // Populates an armor struct from a Lua table.
    ESM::Armor tableToArmor(lua_State* lua, int index)
    {
        const MWLua::Types::DraftTable rec(lua, index);
        auto armor = rec.fromTemplate<ESM::Armor, false>();
        rec.assign("name", armor.mName);
        rec.model(armor.mModel);
        rec.assign("icon", armor.mIcon);
        rec.assign("enchant", armor.mEnchant);
        rec.assign("mwscript", armor.mScript);

        rec.assign("weight", armor.mData.mWeight);
        rec.assign("value", armor.mData.mValue);
        if (const auto type = rec.get<int>("type"))
        {
            const int armorType = *type;
            if (armorType >= 0 && armorType <= ESM::Armor::RBracer)
                armor.mData.mType = armorType;
            else
                throw std::runtime_error("Invalid Armor Type provided: " + std::to_string(armorType));
        }
        rec.assign("health", armor.mData.mHealth);
        rec.assign("baseArmor", armor.mData.mArmor);
        if (const auto value = rec.get<float>("enchantCapacity"))
            armor.mData.mEnchant = static_cast<int32_t>(std::round(*value * 10));

        return armor;
    }
}

namespace MWLua
{
    void addArmorBindings(lua_State* lua, const Context&)
    {
        Native::constants<int>(lua, "TYPE",
            {
                { "Helmet", ESM::Armor::Helmet },
                { "Cuirass", ESM::Armor::Cuirass },
                { "LPauldron", ESM::Armor::LPauldron },
                { "RPauldron", ESM::Armor::RPauldron },
                { "Greaves", ESM::Armor::Greaves },
                { "Boots", ESM::Armor::Boots },
                { "LGauntlet", ESM::Armor::LGauntlet },
                { "RGauntlet", ESM::Armor::RGauntlet },
                { "Shield", ESM::Armor::Shield },
                { "LBracer", ESM::Armor::LBracer },
                { "RBracer", ESM::Armor::RBracer },
            });

        addRecordFunctionBinding<ESM::Armor>(lua);

        Types::addDraftFunction<tableToArmor>(lua);
        Types::RecordFields<ESM::Armor, false> record(lua, "ESM3_Armor");
        record.idProperty(true);
        record.property<[](const ESM::Armor& rec) -> std::string { return rec.mName; }>("name");
        record.model();
        record.icon();
        record.property<[](const ESM::Armor& rec) -> ESM::RefId { return rec.mEnchant; }>("enchant");
        record.property<[](const ESM::Armor& rec) -> ESM::RefId { return rec.mScript; }>("mwscript");
        record.property<[](const ESM::Armor& rec) -> float { return rec.mData.mWeight; }>("weight");
        record.property<[](const ESM::Armor& rec) -> int { return rec.mData.mValue; }>("value");
        record.property<[](const ESM::Armor& rec) -> int { return rec.mData.mType; }>("type");
        record.property<[](const ESM::Armor& rec) -> int { return rec.mData.mHealth; }>("health");
        record.property<[](const ESM::Armor& rec) -> int { return rec.mData.mArmor; }>("baseArmor");
        record.property<[](const ESM::Armor& rec) -> float { return rec.mData.mEnchant * 0.1f; }>("enchantCapacity");
        record.finish();
    }
}
