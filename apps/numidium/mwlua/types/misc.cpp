#include "../nativefunction.hpp"
#include "types.hpp"

#include "nativerecord.hpp"

#include <components/esm3/loadcrea.hpp>
#include <components/esm3/loadmisc.hpp>
#include <components/lua/luastate.hpp>
#include <components/lua/util.hpp>
#include <components/misc/resourcehelpers.hpp>

#include "apps/numidium/mwbase/environment.hpp"
#include "apps/numidium/mwworld/esmstore.hpp"

namespace MWLua
{
    namespace
    {
        template <bool Writable>
        void addUserType(lua_State* lua)
        {
            Types::RecordFields<ESM::Miscellaneous, Writable> record(lua, "ESM3_Miscellaneous");
            record.idProperty(false);

            record.template field<&ESM::Miscellaneous::mName>("name");
            record.model();
            record.template field<&ESM::Miscellaneous::mScript>("mwscript");
            record.icon();
            record.template field<&ESM::Miscellaneous::mData, &ESM::Miscellaneous::MCDTstruct::mValue>("value");
            record.template field<&ESM::Miscellaneous::mData, &ESM::Miscellaneous::MCDTstruct::mWeight>("weight");
            record.template flag<ESM::Miscellaneous::Key, &ESM::Miscellaneous::mData,
                &ESM::Miscellaneous::MCDTstruct::mFlags>("isKey");
            record.finish();
        }
    }

    // Populates a misc struct from a Lua table.
    ESM::Miscellaneous tableToMisc(lua_State* lua, int index)
    {
        const Types::DraftTable rec(lua, index);
        auto misc = rec.fromTemplate<ESM::Miscellaneous>();
        rec.assign("name", misc.mName);
        rec.model(misc.mModel);
        rec.assign("icon", misc.mIcon);
        rec.assign("mwscript", misc.mScript);
        rec.assign("weight", misc.mData.mWeight);
        rec.assign("value", misc.mData.mValue);
        return misc;
    }

    void addMutableMiscType(lua_State* lua)
    {
        addUserType<true>(lua);
    }

    void addMiscellaneousBindings(lua_State* lua, const Context&)
    {
        addRecordFunctionBinding<ESM::Miscellaneous>(lua);
        Types::addDraftFunction<tableToMisc>(lua);

        // Deprecated. Moved to itemData; should be removed later
        Native::bind(lua, "setSoul", [](const GObject& object, std::string_view soulId) {
            ESM::RefId creature = ESM::RefId::deserializeText(soulId);
            const MWWorld::ESMStore& store = *MWBase::Environment::get().getESMStore();

            if (!store.get<ESM::Creature>().search(creature))
            {
                // TODO: Add Support for NPC Souls
                throw std::runtime_error("Cannot use non-existent creature as a soul: " + std::string(soulId));
            }

            object.ptr().getCellRef().setSoul(creature);
        });
        Native::bind(lua, "getSoul", [](const Object& object) { return object.ptr().getCellRef().getSoul(); });
        // Compatibility alias.
        lua_getfield(lua, -1, "getSoul");
        lua_setfield(lua, -2, "soul");

        addUserType<false>(lua);
    }
}