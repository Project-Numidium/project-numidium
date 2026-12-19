#include "../nativefunction.hpp"
#include "types.hpp"

#include "nativerecord.hpp"

#include <components/esm3/loadclot.hpp>
#include <components/lua/luastate.hpp>
#include <components/lua/util.hpp>
#include <components/misc/finitevalues.hpp>
#include <components/misc/resourcehelpers.hpp>
#include <components/resource/resourcesystem.hpp>

#include "apps/numidium/mwbase/environment.hpp"

namespace
{
    // Populates a clothing struct from a Lua table.
    ESM::Clothing tableToClothing(lua_State* lua, int index)
    {
        const MWLua::Types::DraftTable rec(lua, index);
        auto clothing = rec.fromTemplate<ESM::Clothing, false>();

        rec.assign("name", clothing.mName);
        rec.model(clothing.mModel);
        rec.assign("icon", clothing.mIcon);
        rec.assign("mwscript", clothing.mScript);

        rec.assign("enchant", clothing.mEnchant);
        if (const auto value = rec.get<float>("enchantCapacity"))
            clothing.mData.mEnchant = static_cast<int16_t>(std::round(*value * 10));
        rec.assign("weight", clothing.mData.mWeight);
        rec.assign("value", clothing.mData.mValue);
        if (const auto type = rec.get<int>("type"))
        {
            const int clothingType = *type;
            if (clothingType >= 0 && clothingType <= ESM::Clothing::Amulet)
                clothing.mData.mType = clothingType;
            else
                throw std::runtime_error("Invalid Clothing Type provided: " + std::to_string(clothingType));
        }
        return clothing;
    }
}
namespace MWLua
{
    void addClothingBindings(lua_State* lua, const Context&)
    {
        Types::addDraftFunction<tableToClothing>(lua);

        Native::constants<int>(lua, "TYPE",
            {
                { "Amulet", ESM::Clothing::Amulet },
                { "Belt", ESM::Clothing::Belt },
                { "LGlove", ESM::Clothing::LGlove },
                { "Pants", ESM::Clothing::Pants },
                { "RGlove", ESM::Clothing::RGlove },
                { "Ring", ESM::Clothing::Ring },
                { "Robe", ESM::Clothing::Robe },
                { "Shirt", ESM::Clothing::Shirt },
                { "Shoes", ESM::Clothing::Shoes },
                { "Skirt", ESM::Clothing::Skirt },
            });

        addRecordFunctionBinding<ESM::Clothing>(lua);

        Types::RecordFields<ESM::Clothing, false> record(lua, "ESM3_Clothing");
        record.idProperty(true);
        record.property<[](const ESM::Clothing& rec) -> std::string { return rec.mName; }>("name");
        record.model();
        record.icon();
        record.property<[](const ESM::Clothing& rec) -> ESM::RefId { return rec.mEnchant; }>("enchant");
        record.property<[](const ESM::Clothing& rec) -> ESM::RefId { return rec.mScript; }>("mwscript");
        record.property<[](const ESM::Clothing& rec) -> float { return rec.mData.mWeight; }>("weight");
        record.property<[](const ESM::Clothing& rec) -> int { return rec.mData.mValue; }>("value");
        record.property<[](const ESM::Clothing& rec) -> int { return rec.mData.mType; }>("type");
        record.property<[](const ESM::Clothing& rec) -> float { return rec.mData.mEnchant * 0.1f; }>("enchantCapacity");
        record.finish();
    }
}
