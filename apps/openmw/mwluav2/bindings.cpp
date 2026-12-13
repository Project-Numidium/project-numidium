#include "bindings.hpp"

#include "datatypes/colors.hpp"
#include "enums/enums.hpp"
#include "services/contentservice.hpp"
#include "services/cursorservice.hpp"
#include "services/displayservice.hpp"
#include "services/fontservice.hpp"
#include "services/inputactionservice.hpp"
#include "services/l10nservice.hpp"
#include "services/menuservice.hpp"
#include "services/renderservice.hpp"
#include "services/runservice.hpp"
#include "services/saveservice.hpp"
#include "services/scriptsettingsservice.hpp"
#include "services/settingsservice.hpp"
#include "services/soundservice.hpp"
#include "services/userinputservice.hpp"
#include "services/vfsservice.hpp"

#include <components/lua/scriptscontainer.hpp>

namespace LuaV2
{
    using namespace LuaUtil::Binding;

    template <bool Menu>
    int Bindings::initialize(lua_State* lua)
    {
        auto& runtime = *static_cast<UiRuntime*>(lua_touserdata(lua, lua_upvalueindex(1)));
        auto screen = runtime.createScreen(lua, Menu);

        lua_newtable(lua);
        runtime.pushUi(lua, screen);
        lua_setfield(lua, -2, "UI");
        registerColors(lua);
        registerEvents(lua, screen);
        const int openmw = lua_gettop(lua);

        lua_newtable(lua);
        registerRunService(lua, openmw);
        registerUserInputService(lua, screen, *runtime.mUserInput);
        registerL10nService(lua);
        registerContentService(lua);
        registerVfsService(lua, *runtime.mVfs);
        registerFontService(lua);
        registerDisplayService(lua);
        registerRenderService(lua);
        registerSoundService(lua);
        runtime.mCursors->registerService(lua);
        if constexpr (Menu)
        {
            registerMenuService(lua, screen);
            registerSaveService(lua, screen);
            registerScriptSettingsService(lua);
        }
        registerSettingsService(lua, screen);
        registerInputActionService(lua, screen);
        lua_setreadonly(lua, -1, true);
        lua_setfield(lua, -2, "Services");
        pushEnums(lua);
        lua_setfield(lua, -2, "Enum");
        lua_setreadonly(lua, -1, true);
        return 1;
    }

    void Bindings::registerGlobal(UiRuntime& runtime, LuaUtil::ScriptsContainer& scripts, lua_State* lua, bool menu)
    {
        StackGuard guard(lua);
        if (menu)
        {
            runtime.registerUiTypes(lua);
            CursorService::registerTypes(lua);
            registerSaveBindings(lua);
            registerSettingsGroup(lua);
        }
        lua_pushlightuserdata(lua, &runtime);
        if (menu)
            pushFunction<initialize<true>>(lua, 1);
        else
            pushFunction<initialize<false>>(lua, 1);
        scripts.addV2Global("OpenMW", RegistryRef(lua, -1));
    }
}
