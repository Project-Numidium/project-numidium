#include "../nativefunction.hpp"
#include "types.hpp"

#include "../stats.hpp"
#include "actor.hpp"

#include <components/esm3/loadcrea.hpp>
#include <components/lua/luastate.hpp>
#include <components/lua/util.hpp>
#include <components/misc/resourcehelpers.hpp>
#include <components/resource/resourcesystem.hpp>

namespace
{
    ESM::Creature tableToCreature(lua_State* lua, int index)
    {
        const MWLua::Types::DraftTable rec(lua, index);
        auto creature = rec.fromTemplate<ESM::Creature, false>();
        rec.assign("name", creature.mName);
        rec.model(creature.mModel);
        rec.assign("mwscript", creature.mScript);
        rec.assign("baseCreature", creature.mOriginal);
        rec.assign("soulValue", creature.mData.mSoul);
        rec.assign("type", creature.mData.mType);
        rec.assign("baseGold", creature.mData.mGold);
        rec.assign("combatSkill", creature.mData.mCombat);
        rec.assign("magicSkill", creature.mData.mMagic);
        rec.assign("stealthSkill", creature.mData.mStealth);
        rec.withField("attack", [&](lua_State* state, int field) {
            if (!lua_istable(state, field))
                throw std::runtime_error("Expected a table of attack values");
            int slot = 1;
            for (auto& attack : creature.mData.mAttack)
            {
                lua_pushinteger(state, slot++);
                lua_gettable(state, field);
                if (!lua_isnil(state, -1))
                    attack = LuaUtil::Binding::checkInteger(state, -1);
                lua_pop(state, 1);
            }
        });
        rec.flag("canFly", creature.mFlags, ESM::Creature::Flies);
        rec.flag("canSwim", creature.mFlags, ESM::Creature::Swims);
        rec.flag("canUseWeapons", creature.mFlags, ESM::Creature::Weapon);
        rec.flag("canWalk", creature.mFlags, ESM::Creature::Walks);
        rec.flag("isBiped", creature.mFlags, ESM::Creature::Bipedal);
        rec.flag("isEssential", creature.mFlags, ESM::Creature::Essential);
        rec.flag("isRespawning", creature.mFlags, ESM::Creature::Respawn);
        rec.flag("isPersistent", creature.mRecordFlags, ESM::FLAG_Persistent);
        rec.assign("bloodType", creature.mBloodType);
        rec.withField("servicesOffered",
            [&](lua_State* state, int field) { creature.mAiData.mServices = MWLua::readActorServices(state, field); });
        return creature;
    }
}

namespace MWLua
{
    void addCreatureBindings(lua_State* lua, const Context&)
    {
        Native::constants<int>(lua, "TYPE",
            {
                { "Creatures", ESM::Creature::Creatures },
                { "Daedra", ESM::Creature::Daedra },
                { "Undead", ESM::Creature::Undead },
                { "Humanoid", ESM::Creature::Humanoid },
            });
        Types::addDraftFunction<tableToCreature>(lua);

        addRecordFunctionBinding<ESM::Creature>(lua);

        Types::RecordFields<ESM::Creature, false> record(lua, "ESM3_Creature");
        record.idProperty(true);
        record.property<[](const ESM::Creature& rec) -> std::string { return rec.mName; }>("name");
        record.model();
        record.property<[](const ESM::Creature& rec) -> ESM::RefId { return rec.mScript; }>("mwscript");
        record.property<[](const ESM::Creature& rec) -> std::string { return rec.mOriginal.serializeText(); }>(
            "baseCreature");
        record.property<[](const ESM::Creature& rec) -> int { return rec.mData.mSoul; }>("soulValue");
        record.property<[](const ESM::Creature& rec) -> int { return rec.mData.mType; }>("type");
        record.property<[](const ESM::Creature& rec) -> int { return rec.mData.mGold; }>("baseGold");
        record.property<[](const ESM::Creature& rec) -> int { return rec.mData.mCombat; }>("combatSkill");
        record.property<[](const ESM::Creature& rec) -> int { return rec.mData.mMagic; }>("magicSkill");
        record.property<[](const ESM::Creature& rec) -> int { return rec.mData.mStealth; }>("stealthSkill");
        record.stackProperty<[](lua_State* state, const RecordValue<ESM::Creature>& value) {
            lua_createtable(state, 6, 0);
            int index = 1;
            for (const int attack : value.mRecord->mData.mAttack)
            {
                lua_pushinteger(state, attack);
                lua_rawseti(state, -2, index++);
            }
            LuaUtil::wrapReadOnly(state);
        }>("attack");
        record.property<[](const ESM::Creature& rec) -> bool { return rec.mFlags & ESM::Creature::Flies; }>("canFly");
        record.property<[](const ESM::Creature& rec) -> bool { return rec.mFlags & ESM::Creature::Swims; }>("canSwim");
        record.property<[](const ESM::Creature& rec) -> bool { return rec.mFlags & ESM::Creature::Weapon; }>(
            "canUseWeapons");
        record.property<[](const ESM::Creature& rec) -> bool { return rec.mFlags & ESM::Creature::Walks; }>("canWalk");
        record.property<[](const ESM::Creature& rec) -> bool { return rec.mFlags & ESM::Creature::Bipedal; }>(
            "isBiped");
        record.property<[](const ESM::Creature& rec) -> bool { return rec.mFlags & ESM::Creature::Essential; }>(
            "isEssential");
        record.property<[](const ESM::Creature& rec) -> bool { return rec.mFlags & ESM::Creature::Respawn; }>(
            "isRespawning");
        record.property<[](const ESM::Creature& rec) -> bool { return rec.mRecordFlags & ESM::FLAG_Persistent; }>(
            "isPersistent");
        record.property<[](const ESM::Creature& rec) -> int { return rec.mBloodType; }>("bloodType");

        addActorServicesBindings(record);
        record.finish();
    }
}