#include "../nativefunction.hpp"
#include "types.hpp"

#include <components/esm3/loadmisc.hpp>
#include <components/esm3/loadspel.hpp>
#include <components/misc/resourcehelpers.hpp>
#include <components/resource/resourcesystem.hpp>

#include "apps/numidium/mwworld/esmstore.hpp"

namespace MWLua
{

    void addLockableBindings(lua_State* lua)
    {
        Native::bind(lua, "getLockLevel",
            [](const Object& object) { return std::abs(object.ptr().getCellRef().getLockLevel()); });
        Native::bind(lua, "isLocked", [](const Object& object) { return object.ptr().getCellRef().isLocked(); });
        LuaUtil::Binding::setFunction<+[](lua_State* state) -> int {
            const auto& object = Native::read<Object>(state, 1);
            const auto id = object.ptr().getCellRef().getKey();
            const auto& store = MWBase::Environment::get().getESMStore()->get<ESM::Miscellaneous>();
            pushRecord<ESM::Miscellaneous>(state, id.empty() ? nullptr : store.find(id));
            return 1;
        }>(lua, "getKeyRecord");
        Native::bind(lua, "lock", [](const GObject& object, std::optional<int> lockLevel) {
            int level = 1;

            if (lockLevel)
                level = lockLevel.value();
            else if (object.ptr().getCellRef().getLockLevel() < 0)
                level = -object.ptr().getCellRef().getLockLevel();
            else if (object.ptr().getCellRef().getLockLevel() > 0)
                level = object.ptr().getCellRef().getLockLevel();

            object.ptr().getCellRef().lock(level);
        });
        Native::bind(lua, "unlock", [](const GObject& object) {
            if (!object.ptr().getCellRef().isLocked())
                return;
            object.ptr().getCellRef().unlock();
        });
        Native::bind(lua, "setTrapSpell", [](const GObject& object, Native::Value spellOrId) {
            if (lua_isnoneornil(spellOrId.lua, spellOrId.index))
            {
                object.ptr().getCellRef().setTrap(ESM::RefId()); // remove the trap value
                return;
            }
            if (const auto* spell = readNativeRecord<ESM::Spell>(spellOrId.lua, spellOrId.index))
                object.ptr().getCellRef().setTrap(spell->mId);
            else
            {
                ESM::RefId spellId = ESM::RefId::deserializeText(spellOrId.as<std::string_view>());
                const auto& spellStore = MWBase::Environment::get().getESMStore()->get<ESM::Spell>();
                object.ptr().getCellRef().setTrap(spellStore.find(spellId)->mId);
            }
        });
        Native::bind(lua, "setKeyRecord", [](const GObject& object, Native::Value itemOrRecordId) {
            if (lua_isnoneornil(itemOrRecordId.lua, itemOrRecordId.index))
            {
                object.ptr().getCellRef().setKey(ESM::RefId()); // remove the trap value
                return;
            }
            if (const auto* key = readNativeRecord<ESM::Miscellaneous>(itemOrRecordId.lua, itemOrRecordId.index))
                object.ptr().getCellRef().setKey(key->mId);
            else
            {
                ESM::RefId miscId = ESM::RefId::deserializeText(itemOrRecordId.as<std::string_view>());
                const auto& keyStore = MWBase::Environment::get().getESMStore()->get<ESM::Miscellaneous>();
                object.ptr().getCellRef().setKey(keyStore.find(miscId)->mId);
            }
        });
        LuaUtil::Binding::setFunction<+[](lua_State* state) -> int {
            const auto& object = Native::read<Object>(state, 1);
            const auto id = object.ptr().getCellRef().getTrap();
            const auto& store = MWBase::Environment::get().getESMStore()->get<ESM::Spell>();
            pushRecord<ESM::Spell>(state, id.empty() ? nullptr : store.find(id));
            return 1;
        }>(lua, "getTrapSpell");
    }
}
