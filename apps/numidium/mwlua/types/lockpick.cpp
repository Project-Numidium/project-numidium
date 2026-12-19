#include "types.hpp"

#include "nativerecord.hpp"

#include <components/esm3/loadlock.hpp>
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
            Types::RecordFields<ESM::Lockpick, Writable> record(lua, "ESM3_Lockpick");
            record.idProperty(false);

            record.template field<&ESM::Lockpick::mName>("name");
            record.model();
            record.template field<&ESM::Lockpick::mScript>("mwscript");
            record.icon();
            record.template field<&ESM::Lockpick::mData, &ESM::Lockpick::Data::mUses>("maxCondition");
            record.template field<&ESM::Lockpick::mData, &ESM::Lockpick::Data::mValue>("value");
            record.template field<&ESM::Lockpick::mData, &ESM::Lockpick::Data::mWeight>("weight");
            record.template field<&ESM::Lockpick::mData, &ESM::Lockpick::Data::mQuality>("quality");
            record.finish();
        }
    }

    ESM::Lockpick tableToLockpick(lua_State* lua, int index)
    {
        const Types::DraftTable rec(lua, index);
        auto pick = rec.fromTemplate<ESM::Lockpick>();
        rec.assign("name", pick.mName);
        rec.model(pick.mModel);
        rec.assign("mwscript", pick.mScript);
        rec.assign("icon", pick.mIcon);
        rec.assign("maxCondition", pick.mData.mUses);
        rec.assign("value", pick.mData.mValue);
        rec.assign("weight", pick.mData.mWeight);
        rec.assign("quality", pick.mData.mQuality);
        return pick;
    }

    void addMutableLockpickType(lua_State* lua)
    {
        addUserType<true>(lua);
    }

    void addLockpickBindings(lua_State* lua, const Context&)
    {
        addRecordFunctionBinding<ESM::Lockpick>(lua);

        addUserType<false>(lua);
    }
}