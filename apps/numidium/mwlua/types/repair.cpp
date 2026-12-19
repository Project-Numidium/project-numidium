#include "types.hpp"

#include "nativerecord.hpp"

#include <components/esm3/loadrepa.hpp>
#include <components/lua/luastate.hpp>
#include <components/lua/util.hpp>
#include <components/misc/resourcehelpers.hpp>

namespace MWLua
{
    namespace
    {
        template <bool Writable>
        void addUserType(lua_State* lua)
        {
            Types::RecordFields<ESM::Repair, Writable> record(lua, "ESM3_Repair");
            record.idProperty(false);

            record.template field<&ESM::Repair::mName>("name");
            record.model();
            record.template field<&ESM::Repair::mScript>("mwscript");
            record.icon();
            record.template field<&ESM::Repair::mData, &ESM::Repair::Data::mUses>("maxCondition");
            record.template field<&ESM::Repair::mData, &ESM::Repair::Data::mValue>("value");
            record.template field<&ESM::Repair::mData, &ESM::Repair::Data::mWeight>("weight");
            record.template field<&ESM::Repair::mData, &ESM::Repair::Data::mQuality>("quality");
            record.finish();
        }
    }

    ESM::Repair tableToRepair(lua_State* lua, int index)
    {
        const Types::DraftTable rec(lua, index);
        auto repair = rec.fromTemplate<ESM::Repair>();
        rec.assign("name", repair.mName);
        rec.model(repair.mModel);
        rec.assign("mwscript", repair.mScript);
        rec.assign("icon", repair.mIcon);
        rec.assign("maxCondition", repair.mData.mUses);
        rec.assign("value", repair.mData.mValue);
        rec.assign("weight", repair.mData.mWeight);
        rec.assign("quality", repair.mData.mQuality);
        return repair;
    }

    void addMutableRepairType(lua_State* lua)
    {
        addUserType<true>(lua);
    }

    void addRepairBindings(lua_State* lua, const Context&)
    {
        addRecordFunctionBinding<ESM::Repair>(lua);

        addUserType<false>(lua);
    }
}