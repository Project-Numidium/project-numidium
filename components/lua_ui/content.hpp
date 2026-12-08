#ifndef COMPONENTS_LUAUI_CONTENT
#define COMPONENTS_LUAUI_CONTENT

#include <components/lua/binding.hpp>

namespace LuaUtil
{
    class LuaState;
}

namespace LuaUi
{
    void pushContentConstructor(LuaUtil::LuaState& state);

    class ContentView
    {
    public:
        // accepts only Lua tables returned by ui.content
        ContentView(lua_State* lua, int index);
        std::size_t size(lua_State* lua) const;
        void pushAt(lua_State* lua, std::size_t index) const;

    private:
        LuaUtil::Binding::RegistryRef mTable;
    };
}

#endif // COMPONENTS_LUAUI_CONTENT
