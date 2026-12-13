#include "runservice.hpp"

#include "../../bindingcontext.hpp"

namespace LuaV2
{
    using namespace LuaUtil::Binding;

    void registerEvents(lua_State* lua, const std::shared_ptr<UiRuntime::Screen>& screen)
    {
        auto& context = getBindingContext(*screen);
        lua_newtable(lua);
        pushUserdata(lua, signalType, SignalHandle{ screen, context.mPreRender });
        lua_setfield(lua, -2, "OnFrame");
        if (context.mMenu)
        {
            pushUserdata(lua, signalType, SignalHandle{ screen, context.mStateChanged });
            lua_setfield(lua, -2, "OnStateChanged");
        }
        lua_setreadonly(lua, -1, true);
        lua_setfield(lua, -2, "Events");
    }

    void registerRunService(lua_State* lua, int openmw)
    {
        lua_newtable(lua);
        lua_getfield(lua, openmw, "Events");
        lua_getfield(lua, -1, "OnFrame");
        lua_remove(lua, -2);
        lua_setfield(lua, -2, "PreRender");
        lua_setreadonly(lua, -1, true);
        lua_setfield(lua, -2, "RunService");
    }
}
