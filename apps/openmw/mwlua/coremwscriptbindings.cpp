#include "coremwscriptbindings.hpp"

#include <components/lua/readonly.hpp>

#include <components/esm3/loadscpt.hpp>

#include "recordstore.hpp"

namespace MWLua
{
    namespace
    {
        constexpr char scriptType[] = "ESM3_Script";
    }

    template <>
    void pushRecord(lua_State* lua, const ESM::Script* record)
    {
        using namespace LuaUtil::Binding;
        if (!record)
        {
            lua_pushnil(lua);
            return;
        }
        if (luaL_newmetatable(lua, scriptType))
        {
            setFunction<+[](lua_State* state) -> int {
                const auto& script = checkRecord<ESM::Script>(state, scriptType);
                pushString(state, "ESM3_Script[" + script.mId.toDebugString() + "]");
                return 1;
            }>(lua, "__tostring");
            setFunction<+[](lua_State* state) -> int {
                const auto& script = checkRecord<ESM::Script>(state, scriptType);
                const auto key = checkString(state, 2);
                if (key == "id")
                    pushString(state, script.mId.serializeText());
                else if (key == "text")
                    pushString(state, script.mScriptText);
                else
                    lua_pushnil(state);
                return 1;
            }>(lua, "__index");
        }
        lua_pop(lua, 1);
        pushUserdata(lua, scriptType, record);
    }

    void pushCoreMwScriptBindings(lua_State* lua)
    {
        lua_newtable(lua);
        addRecordFunctionBinding<ESM::Script>(lua);
        LuaUtil::wrapReadOnly(lua);
    }
}
