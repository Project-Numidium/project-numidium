#include "types.hpp"

#include "../contentbindings.hpp"
#include "nativerecord.hpp"

#include <components/esm3/loadstat.hpp>
#include <components/lua/luastate.hpp>
#include <components/misc/resourcehelpers.hpp>
#include <components/resource/resourcesystem.hpp>

namespace MWLua
{
    namespace
    {
        template <bool Writable>
        void addUserType(lua_State* lua)
        {
            Types::RecordFields<ESM::Static, Writable> record(lua, "ESM3_Static");
            record.idProperty(false);

            record.model();
            record.finish();
        }
    }

    ESM::Static tableToStatic(lua_State* lua, int index)
    {
        const Types::DraftTable rec(lua, index);
        auto stat = rec.fromTemplate<ESM::Static>();

        rec.model(stat.mModel);

        return stat;
    }

    void addMutableStaticType(lua_State* lua)
    {
        addUserType<true>(lua);
    }

    void addStaticBindings(lua_State* lua, const Context&)
    {
        Types::addDraftFunction<tableToStatic>(lua);
        addRecordFunctionBinding<ESM::Static>(lua);
        addUserType<false>(lua);
    }
}
