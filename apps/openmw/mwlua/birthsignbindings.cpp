#include "birthsignbindings.hpp"

#include <components/esm3/loadbsgn.hpp>
#include <components/misc/resourcehelpers.hpp>
#include <components/resource/resourcesystem.hpp>

#include "idcollectionbindings.hpp"
#include "recordstore.hpp"

namespace MWLua
{
    namespace
    {
        constexpr char birthSignType[] = "ESM3_BirthSign";
    }

    template <>
    void pushRecord(lua_State* lua, const ESM::BirthSign* record)
    {
        using namespace LuaUtil::Binding;
        if (!record)
        {
            lua_pushnil(lua);
            return;
        }
        if (luaL_newmetatable(lua, birthSignType))
        {
            setFunction<+[](lua_State* state) -> int {
                const auto& sign = checkRecord<ESM::BirthSign>(state, birthSignType);
                pushString(state, "ESM3_BirthSign[" + sign.mId.toDebugString() + "]");
                return 1;
            }>(lua, "__tostring");
            setFunction<+[](lua_State* state) -> int {
                const auto& sign = checkRecord<ESM::BirthSign>(state, birthSignType);
                const auto key = checkString(state, 2);
                if (key == "id")
                    pushString(state, sign.mId.serializeText());
                else if (key == "name")
                    pushString(state, sign.mName);
                else if (key == "description")
                    pushString(state, sign.mDescription);
                else if (key == "texture")
                {
                    const auto& vfs = *MWBase::Environment::get().getResourceSystem()->getVFS();
                    pushString(state, Misc::ResourceHelpers::correctTexturePath(sign.mTexture.getNormalized(), vfs));
                }
                else if (key == "spells")
                    pushReadOnlyRefIdTable(state, sign.mPowers.mList);
                else
                    lua_pushnil(state);
                return 1;
            }>(lua, "__index");
        }
        lua_pop(lua, 1);
        pushUserdata(lua, birthSignType, record);
    }

    const ESM::BirthSign* readBirthSign(lua_State* lua, int index)
    {
        const auto* record = static_cast<const ESM::BirthSign* const*>(testUserdata(lua, index, birthSignType));
        return record ? *record : nullptr;
    }

    void pushBirthSignRecordBindings(lua_State* lua)
    {
        lua_newtable(lua);
        addRecordFunctionBinding<ESM::BirthSign>(lua);
        LuaUtil::wrapReadOnly(lua);
    }
}
