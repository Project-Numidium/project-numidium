#include "types.hpp"

#include "nativerecord.hpp"

#include <components/esm3/loadacti.hpp>
#include <components/lua/luastate.hpp>
#include <components/lua/util.hpp>
#include <components/misc/resourcehelpers.hpp>
#include <components/resource/resourcesystem.hpp>

namespace MWLua
{
    namespace
    {
        template <bool Writable>
        void addUserType(lua_State* lua)
        {
            Types::RecordFields<ESM::Activator, Writable> record(lua, "ESM3_Activator");
            record.idProperty(false);

            record.template field<&ESM::Activator::mName>("name");
            record.model();
            record.template field<&ESM::Activator::mScript>("mwscript");
            record.finish();
        }
    }

    // Populates a activator struct from a Lua table.
    ESM::Activator tableToActivator(lua_State* lua, int index)
    {
        const Types::DraftTable rec(lua, index);
        auto activator = rec.fromTemplate<ESM::Activator>();
        rec.assign("name", activator.mName);
        rec.model(activator.mModel);
        rec.assign("mwscript", activator.mScript);
        return activator;
    }

    void addMutableActivatorType(lua_State* lua)
    {
        addUserType<true>(lua);
    }

    void addActivatorBindings(lua_State* lua, const Context&)
    {
        Types::addDraftFunction<tableToActivator>(lua);
        addRecordFunctionBinding<ESM::Activator>(lua);
        addUserType<false>(lua);
    }
}
