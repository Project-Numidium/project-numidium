#include "vfsservice.hpp"

#include <components/lua/binding.hpp>
#include <components/vfs/manager.hpp>
#include <components/vfs/recursivedirectoryiterator.hpp>

namespace LuaV2
{
    using namespace LuaUtil::Binding;

    namespace
    {
        int fileExists(lua_State* state);
        int listFiles(lua_State* state);
    }

    void registerVfsService(lua_State* lua, const VFS::Manager& vfs)
    {
        lua_newtable(lua);
        lua_pushlightuserdata(lua, const_cast<VFS::Manager*>(&vfs));
        setFunction<fileExists>(lua, "FileExists", 1);
        lua_pushlightuserdata(lua, const_cast<VFS::Manager*>(&vfs));
        setFunction<listFiles>(lua, "ListFiles", 1);
        lua_setreadonly(lua, -1, true);
        lua_setfield(lua, -2, "VFSService");
    }

    namespace
    {
        int listFiles(lua_State* state)
        {
            const auto& manager = *static_cast<const VFS::Manager*>(lua_touserdata(state, lua_upvalueindex(1)));
            lua_newtable(state);
            int index = 0;
            for (const auto& path : manager.getRecursiveDirectoryIterator(checkString(state, 1)))
            {
                pushString(state, path.value());
                lua_rawseti(state, -2, ++index);
            }
            return 1;
        }

        int fileExists(lua_State* state)
        {
            const auto& manager = *static_cast<const VFS::Manager*>(lua_touserdata(state, lua_upvalueindex(1)));
            lua_pushboolean(state, manager.exists(VFS::Path::Normalized(checkString(state, 1))));
            return 1;
        }
    }
}
