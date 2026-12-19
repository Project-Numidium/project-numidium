#include "luabindings.hpp"

#include <components/lua/callback.hpp>
#include <components/lua/utilpackage.hpp>
#include <components/lua/vfspackage.hpp>
#include <components/resource/resourcesystem.hpp>

#include "../mwbase/environment.hpp"
#include "../mwbase/world.hpp"
#include "../mwworld/datetimemanager.hpp"

#include "animationbindings.hpp"
#include "camerabindings.hpp"
#include "cellbindings.hpp"
#include "contentbindings.hpp"
#include "corebindings.hpp"
#include "debugbindings.hpp"
#include "inputbindings.hpp"
#include "localscripts.hpp"
#include "markupbindings.hpp"
#include "menuscripts.hpp"
#include "nearbybindings.hpp"
#include "objectbindings.hpp"
#include "postprocessingbindings.hpp"
#include "soundbindings.hpp"
#include "types/types.hpp"
#include "uibindings.hpp"
#include "worldbindings.hpp"

namespace MWLua
{
    namespace
    {
        template <void (*Push)(const Context&)>
        Packages::mapped_type packageFromStack(const Context& context)
        {
            lua_State* lua = context.mLua->unsafeState();
            LuaUtil::Binding::StackGuard guard(lua);
            Push(context);
            return std::make_shared<LuaUtil::Binding::RegistryRef>(lua, -1);
        }

    }

    void initCommonPackages(const Context& context)
    {
        lua_State* lua = context.mLua->unsafeState();
        const auto& environment = MWBase::Environment::get();
        const auto& vfs = *environment.getResourceSystem()->getVFS();
        MWWorld::DateTimeManager* tm = environment.getWorld()->getTimeManager();
        const auto add = [&](const char* name) {
            context.mLua->addCommonPackage(name, lua, -1);
            lua_pop(lua, 1);
        };

        LuaUtil::pushAsyncInitializer(
            lua, [tm] { return tm->getSimulationTime(); }, [tm] { return tm->getGameTime(); });
        add("numidium.async");
        pushMarkupPackage(lua, vfs);
        add("numidium.markup");
        LuaUtil::pushUtilPackage(lua);
        add("numidium.util");
        LuaUtil::pushVfsPackage(lua, vfs);
        add("numidium.vfs");
    }

    Packages initGlobalPackages(const Context& context)
    {
        initObjectBindingsForGlobalScripts(context);
        initCellBindingsForGlobalScripts(context);
        return {
            { "numidium.core", packageFromStack<pushCorePackage>(context) },
            { "numidium.types", packageFromStack<pushTypesPackage>(context) },
            { "numidium.world", packageFromStack<pushWorldPackage>(context) },
        };
    }

    Packages initLocalPackages(const Context& context)
    {
        initObjectBindingsForLocalScripts(context);
        initCellBindingsForLocalScripts(context);
        LocalScripts::initializeSelfPackage(context);
        return {
            { "numidium.animation", packageFromStack<pushAnimationPackage>(context) },
            { "numidium.core", packageFromStack<pushCorePackage>(context) },
            { "numidium.types", packageFromStack<pushTypesPackage>(context) },
            { "numidium.nearby", packageFromStack<pushNearbyPackage>(context) },
        };
    }

    Packages initPlayerPackages(const Context& context)
    {
        lua_State* lua = context.mLua->unsafeState();
        LuaUtil::Binding::StackGuard guard(lua);
        pushDebugPackage(lua, *context.mLuaManager);
        auto debug = std::make_shared<LuaUtil::Binding::RegistryRef>(lua, -1);
        pushCameraPackage(lua);
        auto camera = std::make_shared<LuaUtil::Binding::RegistryRef>(lua, -1);
        return {
            { "numidium.ambient", packageFromStack<pushAmbientPackage>(context) },
            { "numidium.camera", std::move(camera) },
            { "numidium.debug", std::move(debug) },
            { "numidium.input", packageFromStack<pushInputPackage>(context) },
            { "numidium.postprocessing", packageFromStack<pushPostprocessingPackage>(context) },
            { "numidium.ui", packageFromStack<pushUserInterfacePackage>(context) },
        };
    }

    Packages initMenuPackages(const Context& context)
    {
        return {
            { "numidium.core", packageFromStack<pushCorePackage>(context) },
            { "numidium.ambient", packageFromStack<pushAmbientPackage>(context) },
            { "numidium.ui", packageFromStack<pushUserInterfacePackage>(context) },
            { "numidium.menu", packageFromStack<pushMenuPackage>(context) },
            { "numidium.input", packageFromStack<pushInputPackage>(context) },
        };
    }

    Packages initLoadPackages(const Context& context)
    {
        return {
            { "numidium.core", packageFromStack<pushCorePackage>(context) },
            { "numidium.content", packageFromStack<pushContentPackage>(context) },
        };
    }
}
