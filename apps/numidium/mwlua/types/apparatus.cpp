#include "../nativefunction.hpp"
#include "types.hpp"

#include "nativerecord.hpp"

#include <components/esm3/loadappa.hpp>
#include <components/lua/luastate.hpp>
#include <components/lua/util.hpp>
#include <components/misc/resourcehelpers.hpp>

namespace MWLua
{
    namespace
    {
        void validateApparatusType(int value)
        {
            if (value < ESM::Apparatus::MortarPestle || value > ESM::Apparatus::Retort)
                throw std::runtime_error("Invalid apparatus type");
        }

        template <bool Writable>
        void addUserType(lua_State* lua)
        {
            Types::RecordFields<ESM::Apparatus, Writable> record(lua, "ESM3_Apparatus");
            record.idProperty(false);

            record.template field<&ESM::Apparatus::mName>("name");
            record.model();
            record.icon();
            record.template field<&ESM::Apparatus::mScript>("mwscript");
            record.template property<[](const ESM::Apparatus& value) { return value.mData.mType; },
                [](ESM::Apparatus& value, lua_State* state, int index) {
                    const int type = Types::readField<int>(state, index);
                    validateApparatusType(type);
                    value.mData.mType = type;
                }>("type");
            record.template field<&ESM::Apparatus::mData, &ESM::Apparatus::AADTstruct::mQuality>("quality");
            record.template field<&ESM::Apparatus::mData, &ESM::Apparatus::AADTstruct::mWeight>("weight");
            record.template field<&ESM::Apparatus::mData, &ESM::Apparatus::AADTstruct::mValue>("value");
            record.finish();
        }
    }

    void addApparatusTypeConstants(lua_State* lua)
    {
        Native::constants(lua, "TYPE",
            {
                { "MortarPestle", ESM::Apparatus::MortarPestle },
                { "Alembic", ESM::Apparatus::Alembic },
                { "Calcinator", ESM::Apparatus::Calcinator },
                { "Retort", ESM::Apparatus::Retort },
            });
    }

    ESM::Apparatus tableToApparatus(lua_State* lua, int index)
    {
        const Types::DraftTable rec(lua, index);
        auto apparatus = rec.fromTemplate<ESM::Apparatus>();
        rec.assign("name", apparatus.mName);
        rec.model(apparatus.mModel);
        rec.assign("icon", apparatus.mIcon);
        rec.assign("mwscript", apparatus.mScript);
        rec.assign("type", apparatus.mData.mType);
        validateApparatusType(apparatus.mData.mType);
        rec.assign("quality", apparatus.mData.mQuality);
        rec.assign("weight", apparatus.mData.mWeight);
        rec.assign("value", apparatus.mData.mValue);
        return apparatus;
    }

    void addMutableApparatusType(lua_State* lua)
    {
        addUserType<true>(lua);
    }

    void addApparatusBindings(lua_State* lua, const Context&)
    {
        addRecordFunctionBinding<ESM::Apparatus>(lua);
        addApparatusTypeConstants(lua);
        addUserType<false>(lua);
    }
}
