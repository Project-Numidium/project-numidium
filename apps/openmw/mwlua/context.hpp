#ifndef MWLUA_CONTEXT_H
#define MWLUA_CONTEXT_H

#include <components/lua/luastate.hpp>

namespace LuaUtil
{
    class LuaState;
    class UserdataSerializer;
}

namespace MWLua
{
    class LuaEvents;
    class LuaManager;
    class ObjectLists;

    struct Context
    {
        enum Type
        {
            Menu,
            Global,
            Local,
            Load,
        };
        Type mType;
        LuaManager* mLuaManager = nullptr;
        LuaUtil::LuaState* mLua = nullptr;
        LuaUtil::UserdataSerializer* mSerializer = nullptr;
        ObjectLists* mObjectLists = nullptr;
        LuaEvents* mLuaEvents = nullptr;

        std::string_view typeName() const
        {
            switch (mType)
            {
                case Menu:
                    return "menu";
                case Global:
                    return "global";
                case Local:
                    return "local";
                case Load:
                    return "load";
                default:
                    throw std::domain_error("Unhandled context type");
            }
        }
    };

}

#endif // MWLUA_CONTEXT_H
