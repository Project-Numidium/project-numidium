#ifndef OPENMW_MWLUAV2_CLASSES_SERVICES_VFSSERVICE_HPP
#define OPENMW_MWLUAV2_CLASSES_SERVICES_VFSSERVICE_HPP

struct lua_State;

namespace VFS
{
    class Manager;
}

namespace LuaV2
{
    void registerVfsService(lua_State* lua, const VFS::Manager& vfs);
}

#endif
