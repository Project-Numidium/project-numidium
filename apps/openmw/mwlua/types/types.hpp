#ifndef MWLUA_TYPES_H
#define MWLUA_TYPES_H

#include <components/esm/defs.hpp>
#include <components/lua/luastate.hpp>

#include "../context.hpp"
#include "../recordstore.hpp"

namespace MWLua
{
    // `getLiveCellRefType()` is not exactly what we usually mean by "type" because some refids have special meaning.
    // This function handles these special refids (and by this adds some performance overhead).
    // We use this "fixed" type in Lua because we don't want to expose the weirdness of Morrowind internals to our API.
    // TODO: Implement https://gitlab.com/OpenMW/openmw/-/issues/6617 and make `MWWorld::PtrBase::getType` work the
    // same as `getLiveCellRefType`.
    unsigned int getLiveCellRefType(const MWWorld::LiveCellRefBase* ref);

    std::string_view getLuaObjectTypeName(ESM::RecNameInts type, std::string_view fallback = "Unknown");
    std::string_view getLuaObjectTypeName(const MWWorld::Ptr& ptr);
    const MWWorld::Ptr& verifyType(ESM::RecNameInts type, const MWWorld::Ptr& ptr);

    void pushTypeToPackageTable(lua_State* lua);
    void pushPackageToTypeTable(lua_State* lua);

    void pushTypesPackage(const Context& context);

    // used in initTypesPackage
    void addActivatorBindings(lua_State* lua, const Context& context);
    ESM::Activator tableToActivator(lua_State* lua, int index);
    void addMutableActivatorType(lua_State* lua);
    void addBodyPartBindings(lua_State* lua, const Context& context);
    void addBookBindings(lua_State* lua, const Context& context);
    ESM::Book tableToBook(lua_State* lua, int index);
    void addMutableBookType(lua_State* lua);
    void addContainerBindings(lua_State* lua, const Context& context);
    void addDoorBindings(lua_State* lua, const Context& context);
    ESM::Door tableToDoor(lua_State* lua, int index);
    void addMutableDoorType(lua_State* lua);
    void addItemBindings(lua_State* lua, const Context& context);
    void addActorBindings(lua_State* lua, const Context& context);
    void addWeaponBindings(lua_State* lua, const Context& context);
    void addNpcBindings(lua_State* lua, const Context& context);
    void addPlayerBindings(lua_State* lua, const Context& context);
    void addCreatureBindings(lua_State* lua, const Context& context);
    void addLockpickBindings(lua_State* lua, const Context& context);
    ESM::Lockpick tableToLockpick(lua_State* lua, int index);
    void addMutableLockpickType(lua_State* lua);
    void addProbeBindings(lua_State* lua, const Context& context);
    ESM::Probe tableToProbe(lua_State* lua, int index);
    void addMutableProbeType(lua_State* lua);
    void addApparatusBindings(lua_State* lua, const Context& context);
    ESM::Apparatus tableToApparatus(lua_State* lua, int index);
    void addMutableApparatusType(lua_State* lua);
    void addApparatusTypeConstants(lua_State* lua);
    void addRepairBindings(lua_State* lua, const Context& context);
    ESM::Repair tableToRepair(lua_State* lua, int index);
    void addMutableRepairType(lua_State* lua);
    void addMiscellaneousBindings(lua_State* lua, const Context& context);
    ESM::Miscellaneous tableToMisc(lua_State* lua, int index);
    void addMutableMiscType(lua_State* lua);
    void addPotionBindings(lua_State* lua, const Context& context);
    ESM::Potion tableToPotion(lua_State* lua, int index);
    void addIngredientBindings(lua_State* lua, const Context& context);
    void addMutableIngredientType(lua_State* lua);
    ESM::Ingredient tableToIngredient(lua_State* lua, int index);
    void addArmorBindings(lua_State* lua, const Context& context);
    void addLockableBindings(lua_State* lua);
    void addClothingBindings(lua_State* lua, const Context& context);
    void addStaticBindings(lua_State* lua, const Context& context);
    ESM::Static tableToStatic(lua_State* lua, int index);
    void addMutableStaticType(lua_State* lua);
    void addLightBindings(lua_State* lua, const Context& context);
    ESM::Light tableToLight(lua_State* lua, int index);
    void addMutableLightType(lua_State* lua);
    void addLevelledCreatureBindings(lua_State* lua, const Context& context);
    ESM::CreatureLevList tableToCreatureLevList(lua_State* lua, int index);
    void addMutableCreatureLevListType(lua_State* lua);
    void pushLevelledItemBindings(lua_State* lua);
    ESM::ItemLevList tableToItemLevList(lua_State* lua, int index);
    void addMutableItemLevListType(lua_State* lua);

    void addESM4DoorBindings(lua_State* lua, const Context& context);
    void addESM4TerminalBindings(lua_State* lua, const Context& context);
}

#endif // MWLUA_TYPES_H
