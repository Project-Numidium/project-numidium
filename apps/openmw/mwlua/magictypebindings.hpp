#ifndef MWLUA_MAGICTYPEBINDINGS_H
#define MWLUA_MAGICTYPEBINDINGS_H

struct lua_State;

namespace ESM
{
    struct EffectList;
    struct Enchantment;
    struct IndexedENAMstruct;
    struct MagicEffect;
    struct Potion;
    struct Spell;
}

namespace MWLua
{
    void addSpellBindings(lua_State*);
    void addMutableSpellType(lua_State* lua);
    ESM::Spell tableToSpell(lua_State* lua, int index);
    void addEnchantmentBindings(lua_State*);
    void addMutableEnchantmentType(lua_State* lua);
    ESM::Enchantment tableToEnchantment(lua_State* lua, int index);
    void addEffectParamsBindings(lua_State*);
    void pushEffectParams(lua_State* lua, const ESM::IndexedENAMstruct& effect);

    void addPotionType(lua_State* lua);
    void addMutablePotionType(lua_State* lua);

    ESM::EffectList tableToEffectList(lua_State* lua, int index);

    void addMagicEffectType(lua_State*);
    void addMutableMagicEffectType(lua_State* lua);
    ESM::MagicEffect tableToMagicEffect(lua_State* lua, int index);
}

#endif // MWLUA_MAGICTYPEBINDINGS_H
