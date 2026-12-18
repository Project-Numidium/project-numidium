#include "interactionviewservice.hpp"

#include "../../../mwbase/environment.hpp"
#include "../../../mwgui/windowmanagerimp.hpp"
#include "../ui.hpp"

#include <cmath>
#include <components/lua/binding.hpp>

namespace LuaV2
{
    using namespace LuaUtil::Binding;
    namespace
    {
        int enable(lua_State* lua);
        int getRevision(lua_State* lua);
        int getPage(lua_State* lua);
        int choose(lua_State* lua);
    }

    void registerInteractionViewService(lua_State* lua, UiRuntime& ui)
    {
        lua_newtable(lua);
        lua_pushlightuserdata(lua, &ui);
        setFunction<enable>(lua, "Enable", 1);
        setFunction<getRevision>(lua, "GetRevision");
        setFunction<getPage>(lua, "GetPage");
        setFunction<choose>(lua, "Choose");
        lua_setreadonly(lua, -1, true);
        lua_setfield(lua, -2, "InteractionViewService");
    }

    namespace
    {
        MWGui::WindowManager& windows()
        {
            return static_cast<MWGui::WindowManager&>(*MWBase::Environment::get().getWindowManager());
        }

        int enable(lua_State* lua)
        {
            auto& ui = *static_cast<UiRuntime*>(lua_touserdata(lua, lua_upvalueindex(1)));
            ui.mDialoguesEnabled = true;
            return 0;
        }

        int getRevision(lua_State* lua)
        {
            lua_pushnumber(lua, static_cast<double>(windows().scriptDialogRevision()));
            return 1;
        }

        int getPage(lua_State* lua)
        {
            const auto revision = windows().scriptDialogRevision();
            if (!revision)
            {
                lua_pushnil(lua);
                return 1;
            }
            const auto page = windows().scriptDialog();
            lua_newtable(lua);
            lua_pushnumber(lua, static_cast<double>(revision));
            lua_setfield(lua, -2, "Revision");
            pushString(lua, page.mTitle);
            lua_setfield(lua, -2, "Title");
            pushString(lua, page.mText);
            lua_setfield(lua, -2, "Text");
            lua_pushboolean(lua, page.mCanClose);
            lua_setfield(lua, -2, "CanClose");
            lua_pushboolean(lua, page.mHours);
            lua_setfield(lua, -2, "Hours");
            if (page.mDisposition >= 0)
            {
                lua_pushnumber(lua, page.mDisposition);
                lua_setfield(lua, -2, "Disposition");
            }
            lua_newtable(lua);
            int index = 0;
            for (const auto& option : page.mOptions)
            {
                pushString(lua, option);
                lua_rawseti(lua, -2, ++index);
            }
            lua_setreadonly(lua, -1, true);
            lua_setfield(lua, -2, "Options");
            lua_setreadonly(lua, -1, true);
            return 1;
        }

        int choose(lua_State* lua)
        {
            const auto revision = checkNumber(lua, 2);
            const auto index = checkNumber(lua, 3);
            const auto hours = lua_isnoneornil(lua, 4) ? 1 : checkNumber(lua, 4);
            lua_pushboolean(lua,
                revision == windows().scriptDialogRevision() && index >= 0 && index <= 65535
                    && std::floor(index) == index && hours >= 1 && hours <= 24 && std::floor(hours) == hours
                    && windows().queueDialogChoice(static_cast<std::uint64_t>(revision),
                        static_cast<std::size_t>(index), static_cast<int>(hours)));
            return 1;
        }
    }
}
