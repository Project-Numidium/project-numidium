#ifndef MWLUA_ACTOR_H
#define MWLUA_ACTOR_H

#include <components/esm/defs.hpp>
#include <components/esm3/loadclas.hpp>
#include <components/lua/readonly.hpp>
#include <components/misc/convert.hpp>

#include "../../mwworld/esmstore.hpp"

#include "nativerecord.hpp"
#include "servicesoffered.hpp"

namespace MWLua
{
    inline int readActorServices(lua_State* lua, int index)
    {
        const Types::DraftTable services(lua, index);
        int flags = 0;
        for (const auto& [mask, name] : ServiceNames)
        {
            if (services.get<bool>(name.data()).value_or(false))
                flags |= mask;
        }
        return flags;
    }

    template <class T>
    void addActorServicesBindings(Types::RecordFields<T, false>& record)
    {
        using namespace LuaUtil::Binding;
        record.template stackProperty<[](lua_State* lua, const RecordValue<T>& value) {
            const auto& actor = *value.mRecord;
            int services = actor.mAiData.mServices;
            if constexpr (std::is_same_v<T, ESM::NPC>)
            {
                if (actor.mFlags & ESM::NPC::Autocalc)
                    services = MWBase::Environment::get()
                                   .getESMStore()
                                   ->get<ESM::Class>()
                                   .find(actor.mClass)
                                   ->mData.mServices;
            }
            lua_createtable(lua, 0, static_cast<int>(ServiceNames.size()) + 1);
            for (const auto& [flag, name] : ServiceNames)
            {
                lua_pushboolean(lua, (services & flag) != 0);
                lua_setfield(lua, -2, name.data());
            }
            lua_pushboolean(lua, !actor.getTransport().empty());
            lua_setfield(lua, -2, "Travel");
            LuaUtil::wrapReadOnly(lua);
        }>("servicesOffered");
        record.template stackProperty<[](lua_State* lua, const RecordValue<T>& value) {
            const auto& transport = value.mRecord->getTransport();
            lua_createtable(lua, static_cast<int>(transport.size()), 0);
            int index = 1;
            for (const auto& dest : transport)
            {
                ESM::RefId cellId;
                if (dest.mCellName.empty())
                {
                    const auto cell = ESM::positionToExteriorCellLocation(dest.mPos.pos[0], dest.mPos.pos[1]);
                    cellId = ESM::RefId::esm3ExteriorCell(cell.mX, cell.mY);
                }
                else
                    cellId = ESM::RefId::stringRefId(dest.mCellName);
                lua_createtable(lua, 0, 3);
                LuaUtil::pushMathValue(lua, LuaUtil::asTransform(Misc::Convert::makeGlmQuat(dest.mPos.rot)));
                lua_setfield(lua, -2, "rotation");
                LuaUtil::pushMathValue(lua, Misc::Convert::toGlm(dest.mPos.asVec3()));
                lua_setfield(lua, -2, "position");
                pushString(lua, cellId.serializeText());
                lua_setfield(lua, -2, "cellId");
                LuaUtil::wrapReadOnly(lua);
                lua_rawseti(lua, -2, index++);
            }
            LuaUtil::wrapReadOnly(lua);
        }>("travelDestinations");
    }
}
#endif
