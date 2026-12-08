#ifndef MWLUA_IDCOLLECTIONBINDINGS_H
#define MWLUA_IDCOLLECTIONBINDINGS_H

#include <functional>

#include <components/esm/refid.hpp>
#include <components/lua/binding.hpp>
#include <components/lua/readonly.hpp>

namespace MWLua
{
    template <class C, class P = std::identity>
    void pushReadOnlyRefIdTable(lua_State* lua, const C& container, P projection = {})
    {
        lua_newtable(lua);
        int index = 1;
        for (const auto& element : container)
        {
            ESM::RefId id = projection(element);
            if (!id.empty())
            {
                LuaUtil::Binding::pushString(lua, id.serializeText());
                lua_rawseti(lua, -2, index++);
            }
        }
        LuaUtil::wrapReadOnly(lua);
    }
}

#endif
