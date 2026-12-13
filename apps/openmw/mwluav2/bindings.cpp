#include "bindings.hpp"

#include "datatypes/colors.hpp"
#include "enums/enums.hpp"
#include "classes/services/contentservice.hpp"
#include "classes/services/cursorservice.hpp"
#include "classes/services/displayservice.hpp"
#include "classes/services/fontservice.hpp"
#include "classes/services/inputactionservice.hpp"
#include "classes/services/l10nservice.hpp"
#include "classes/services/menuservice.hpp"
#include "classes/services/networkservice.hpp"
#include "classes/services/renderservice.hpp"
#include "classes/services/runservice.hpp"
#include "classes/services/saveservice.hpp"
#include "classes/services/scriptsettingsservice.hpp"
#include "classes/services/settingsservice.hpp"
#include "classes/services/soundservice.hpp"
#include "classes/services/userinputservice.hpp"
#include "classes/services/vfsservice.hpp"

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
            auto& network = *static_cast<NetworkService*>(lua_touserdata(lua, lua_upvalueindex(2)));
            network.registerService(lua, screen);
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

    void Bindings::registerGlobal(UiRuntime& runtime, LuaUtil::ScriptsContainer& scripts, lua_State* lua,
        bool menu, NetworkService& network)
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
        {
            lua_pushlightuserdata(lua, &network);
            pushFunction<initialize<true>>(lua, 2);
        }
        else
            pushFunction<initialize<false>>(lua, 1);
        scripts.addV2Global("OpenMW", RegistryRef(lua, -1));
    }
}
