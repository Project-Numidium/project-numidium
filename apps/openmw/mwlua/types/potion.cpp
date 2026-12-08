#include "types.hpp"

#include "../magictypebindings.hpp"
#include "nativerecord.hpp"

#include <components/esm3/loadalch.hpp>
#include <components/lua/luastate.hpp>
#include <components/lua/util.hpp>
#include <components/misc/finitevalues.hpp>
#include <components/misc/resourcehelpers.hpp>

namespace MWLua
{
    // Populates a potion struct from a Lua table.
    ESM::Potion tableToPotion(lua_State* lua, int index)
    {
        const Types::DraftTable rec(lua, index);
        auto potion = rec.fromTemplate<ESM::Potion>();
        rec.assign("name", potion.mName);
        rec.model(potion.mModel);
        rec.assign("icon", potion.mIcon);
        rec.assign("mwscript", potion.mScript);
        rec.assign("weight", potion.mData.mWeight);
        rec.assign("value", potion.mData.mValue);
        rec.withField(
            "effects", [&](lua_State* state, int field) { potion.mEffects = tableToEffectList(state, field); });
        if (const auto flag = rec.get<bool>("isAutocalc"))
            potion.mData.mFlags = *flag ? ESM::Potion::Autocalc : 0;
        return potion;
    }

    void addPotionBindings(lua_State* lua, const Context&)
    {
        addRecordFunctionBinding<ESM::Potion>(lua);

        // Creates a new potion struct but does not store it in MWWorld::ESMStore.
        // Global scripts can use world.createRecord to add the potion to the world.
        // Note: This potion instance must be owned by lua, so we return it
        // by value.
        Types::addDraftFunction<tableToPotion>(lua);

        addPotionType(lua);
    }
}
