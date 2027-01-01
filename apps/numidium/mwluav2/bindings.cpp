#include "bindings.hpp"
#include "client.hpp"

#include "classes/services/contentservice.hpp"
#include "classes/services/cursorservice.hpp"
#include "classes/services/displayservice.hpp"
#include "classes/services/fontservice.hpp"
#include "classes/services/inputactionservice.hpp"
#include "classes/services/interactionviewservice.hpp"
#include "classes/services/inventoryviewservice.hpp"
#include "classes/services/l10nservice.hpp"
#include "classes/services/loadingservice.hpp"
#include "classes/services/mapservice.hpp"
#include "classes/services/menuservice.hpp"
#include "classes/services/morrowindcharacterservice.hpp"
#include "classes/services/networkservice.hpp"
#include "classes/services/performanceservice.hpp"
#include "classes/services/playercontrolservice.hpp"
#include "classes/services/renderservice.hpp"
#include "classes/services/rendertextureservice.hpp"
#include "classes/services/runservice.hpp"
#include "classes/services/saveservice.hpp"
#include "classes/services/scriptsettingsservice.hpp"
#include "classes/services/settingsservice.hpp"
#include "classes/services/shaderservice.hpp"
#include "classes/services/soundservice.hpp"
#include "classes/services/uiservice.hpp"
#include "classes/services/userinputservice.hpp"
#include "classes/services/vfsservice.hpp"
#include "classes/widget.hpp"
#include "datatypes/colors.hpp"
#include "enums/enums.hpp"

#include <components/lua/binding.hpp>
#include <components/luav2/datatypes/math.hpp>
#include <components/luav2/runtime.hpp>
#include <components/luav2/gameservices.hpp>
#include <components/luav2/signal.hpp>
#include <components/luav2/physicsservice.hpp>

namespace LuaV2
{
    void Bindings::registerTypes(lua_State* lua)
    {
        CursorService::registerTypes(lua);
        registerSettingsGroup(lua);
    }

    void Bindings::startClient(const Source& entry, Runtime& scope, Client& client, bool application)
    {
        auto& ui = client.ui();
        auto screen = ui.createScreen(application);
        try
        {
            scope.startEntry(
                entry, [&](lua_State* lua, int require) { pushClient(lua, require, scope, client, screen); });
        }
        catch (...)
        {
            screen->close();
            std::erase(ui.mScreens, screen);
            throw;
        }
    }

    void Bindings::pushClient(lua_State* lua, int require, Runtime& scope, Client& client,
        const std::shared_ptr<UiRuntime::Screen>& screen)
    {
        lua_newtable(lua);
        auto& runtime = client.ui();
        runtime.pushUi(lua, screen, require);
        lua_setfield(lua, -2, "UI");
        scope.copyGameRecords(lua);
        Math::registerTypes(lua);
        registerColors(lua);
        registerEvents(lua, screen);
        const int numidium = lua_gettop(lua);

        lua_newtable(lua);
        registerRunService(lua, numidium, scope.stopping(), screen, runtime.mMultiplayer);
        runtime.mUiService->registerService(lua, screen, runtime);
        registerUserInputService(lua, screen, *runtime.mUserInput);
        registerContentService(lua);
        registerFallbackStrings(lua);
        registerVfsService(lua, *runtime.mVfs);
        registerFontService(lua);
        registerDisplayService(lua);
        runtime.mCursors->registerService(lua);
        registerSettingsService(lua, screen);
        registerInputActionService(lua, screen, client.controls());
        if (screen->mContext.mApplication)
        {
            client.loading().registerService(lua, screen);
            screen->mContext.mServices = LuaUtil::Binding::RegistryRef(lua, -1);
        }
        else
        {
            registerL10nService(lua);
            registerSoundService(lua);
            if (!client.network().usesReplicaScene())
            {
                registerRenderService(lua);
                registerRenderTextureService(lua, screen);
            }
            pushPhysicsService(lua, client.cast(), scope.worldBindings(), &client.raycast());
            lua_setfield(lua, -2, "PhysicsService");
            scope.copyWorldServices(lua);
            if (auto* lighting = client.lightingProfile())
                registerLightingService(lua, *lighting);
            if (!client.network().usesReplicaScene())
            {
                registerMorrowindCharacterService(lua, screen, scope);
                registerInventoryViewService(lua, runtime);
                registerMapService(lua);
                registerInteractionViewService(lua, runtime);
            }
            else
                client.camera().registerService(lua, false);
            runtime.mWorldInput = std::make_unique<RuntimeSignal>();
            PlayerControlService::registerWorldService(lua, *scope.worldBindings(), *runtime.mWorldInput);
        }
        publishGameServices(lua);
        lua_setreadonly(lua, -1, true);
        lua_setfield(lua, -2, "Services");
        pushEnums(lua);
        lua_setfield(lua, -2, "Enum");
        lua_setreadonly(lua, -1, true);
    }

    // Keep the original Services table so aliases captured at startup see each new service.
    void Bindings::contentLoaded(lua_State* lua, const std::shared_ptr<UiRuntime::Screen>& screen)
    {
        screen->mContext.mServices.push(lua);
        lua_setreadonly(lua, -1, false);
        registerL10nService(lua);
        registerSoundService(lua);
        lua_setreadonly(lua, -1, true);
        lua_pop(lua, 1);
    }

    void Bindings::engineReady(lua_State* lua, Client& client, const std::shared_ptr<UiRuntime::Screen>& screen)
    {
        auto& services = screen->mContext.mServices;
        services.push(lua);
        lua_setreadonly(lua, -1, false);
        registerMenuService(lua);
        registerPerformanceService(lua, client.performance());
        if (auto* shaders = client.shaders())
        {
            shaders->registerService(lua);
            registerLightingService(lua, *client.lightingProfile());
        }
        if (!client.network().usesReplicaScene())
        {
            registerRenderService(lua);
            registerRenderTextureService(lua, screen);
            pushPhysicsService(lua, client.cast(), nullptr, &client.raycast());
            lua_setfield(lua, -2, "PhysicsService");
            registerScriptSettingsService(lua);
        }
        client.camera().registerService(lua, !client.network().usesReplicaScene());
        registerSaveService(lua, !client.network().usesReplicaScene());
        client.network().registerService(lua, screen);
        client.controls().registerService(lua);
        lua_setreadonly(lua, -1, true);
        lua_pop(lua, 1);
        services = {};
    }
}
