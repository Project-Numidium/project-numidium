#include "types.hpp"

#include "nativerecord.hpp"

#include <components/esm3/loadprob.hpp>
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
            Types::RecordFields<ESM::Probe, Writable> record(lua, "ESM3_Probe");
            record.idProperty(false);

            record.template field<&ESM::Probe::mName>("name");
            record.model();
            record.template field<&ESM::Probe::mScript>("mwscript");
            record.icon();
            record.template field<&ESM::Probe::mData, &ESM::Probe::Data::mUses>("maxCondition");
            record.template field<&ESM::Probe::mData, &ESM::Probe::Data::mValue>("value");
            record.template field<&ESM::Probe::mData, &ESM::Probe::Data::mWeight>("weight");
            record.template field<&ESM::Probe::mData, &ESM::Probe::Data::mQuality>("quality");
            record.finish();
        }
    }

    ESM::Probe tableToProbe(lua_State* lua, int index)
    {
        const Types::DraftTable rec(lua, index);
        auto probe = rec.fromTemplate<ESM::Probe>();
        rec.assign("name", probe.mName);
        rec.model(probe.mModel);
        rec.assign("mwscript", probe.mScript);
        rec.assign("icon", probe.mIcon);
        rec.assign("maxCondition", probe.mData.mUses);
        rec.assign("value", probe.mData.mValue);
        rec.assign("weight", probe.mData.mWeight);
        rec.assign("quality", probe.mData.mQuality);
        return probe;
    }

    void addMutableProbeType(lua_State* lua)
    {
        addUserType<true>(lua);
    }

    void addProbeBindings(lua_State* lua, const Context&)
    {
        addRecordFunctionBinding<ESM::Probe>(lua);
        Types::addDraftFunction<tableToProbe>(lua);
        addUserType<false>(lua);
    }
}