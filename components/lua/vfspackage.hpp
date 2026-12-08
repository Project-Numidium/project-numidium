#ifndef COMPONENTS_LUA_VFSPACKAGE_H
#define COMPONENTS_LUA_VFSPACKAGE_H

struct lua_State;

namespace VFS
{
    class Manager;
}

namespace LuaUtil
{
    void pushVfsPackage(lua_State* lua, const VFS::Manager& vfs);
}

#endif
