#ifndef MWLUA_MARKUPBINDINGS_H
#define MWLUA_MARKUPBINDINGS_H

struct lua_State;

namespace VFS
{
    class Manager;
}

namespace MWLua
{
    void pushMarkupPackage(lua_State* lua, const VFS::Manager& vfs);
}

#endif // MWLUA_MARKUPBINDINGS_H
