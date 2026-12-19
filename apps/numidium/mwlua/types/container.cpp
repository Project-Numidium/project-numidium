#include "types.hpp"

#include "../nativefunction.hpp"
#include "nativerecord.hpp"

#include <components/esm3/loadcont.hpp>
#include <components/lua/luastate.hpp>
#include <components/lua/util.hpp>
#include <components/misc/finitevalues.hpp>
#include <components/misc/resourcehelpers.hpp>
#include <components/resource/resourcesystem.hpp>

#include "apps/numidium/mwworld/class.hpp"

namespace
{
    ESM::Container tableToContainer(lua_State* lua, int index)
    {
        const MWLua::Types::DraftTable rec(lua, index);
        auto cont = rec.fromTemplate<ESM::Container, false>();

        // Basic fields
        rec.assign("name", cont.mName);
        rec.model(cont.mModel);
        rec.assign("mwscript", cont.mScript);
        rec.assign("weight", cont.mWeight);

        // Flags
        rec.flag("isOrganic", cont.mFlags, ESM::Container::Organic);

        rec.flag("isRespawning", cont.mFlags, ESM::Container::Respawn);

        return cont;
    }
}

namespace MWLua
{

    static const MWWorld::Ptr& containerPtr(const Object& o)
    {
        return verifyType(ESM::REC_CONT, o.ptr());
    }

    void addContainerBindings(lua_State* lua, const Context&)
    {
        LuaUtil::Binding::setFunction<+[](lua_State* state) -> int {
            if (const auto* object = readObjectOrCell<LObject>(state, 1))
                pushInventory(state, Inventory<LObject>{ *object });
            else
                pushInventory(state, Inventory<GObject>{ checkObjectOrCell<GObject>(state, 1) });
            return 1;
        }>(lua, "content");
        Native::bind(lua, "getEncumbrance", [](const Object& object) {
            const MWWorld::Ptr& ptr = containerPtr(object);
            return ptr.getClass().getEncumbrance(ptr);
        });
        Native::bind(lua, "getCapacity", [](const Object& object) {
            const MWWorld::Ptr& ptr = containerPtr(object);
            return ptr.getClass().getCapacity(ptr);
        });

        // Compatibility aliases.
        lua_getfield(lua, -1, "content");
        lua_setfield(lua, -2, "inventory");
        lua_getfield(lua, -1, "getEncumbrance");
        lua_setfield(lua, -2, "encumbrance");
        lua_getfield(lua, -1, "getCapacity");
        lua_setfield(lua, -2, "capacity");
        Types::addDraftFunction<tableToContainer>(lua);
        addRecordFunctionBinding<ESM::Container>(lua);

        Types::RecordFields<ESM::Container, false> record(lua, "ESM3_Container");
        record.idProperty(true);
        record.property<[](const ESM::Container& rec) -> std::string { return rec.mName; }>("name");
        record.model();
        record.property<[](const ESM::Container& rec) -> ESM::RefId { return rec.mScript; }>("mwscript");
        record.property<[](const ESM::Container& rec) -> float { return rec.mWeight; }>("weight");
        record.property<[](const ESM::Container& rec) -> bool { return rec.mFlags & ESM::Container::Organic; }>(
            "isOrganic");
        record.property<[](const ESM::Container& rec) -> bool { return rec.mFlags & ESM::Container::Respawn; }>(
            "isRespawning");
        record.finish();
    }
}
