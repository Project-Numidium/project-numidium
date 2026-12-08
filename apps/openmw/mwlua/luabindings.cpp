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
        add("openmw.async");
        pushMarkupPackage(lua, vfs);
        add("openmw.markup");
        LuaUtil::pushUtilPackage(lua);
        add("openmw.util");
        LuaUtil::pushVfsPackage(lua, vfs);
        add("openmw.vfs");
    }

    Packages initGlobalPackages(const Context& context)
    {
        initObjectBindingsForGlobalScripts(context);
        initCellBindingsForGlobalScripts(context);
        return {
            { "openmw.core", packageFromStack<pushCorePackage>(context) },
            { "openmw.types", packageFromStack<pushTypesPackage>(context) },
            { "openmw.world", packageFromStack<pushWorldPackage>(context) },
        };
    }

    Packages initLocalPackages(const Context& context)
    {
        initObjectBindingsForLocalScripts(context);
        initCellBindingsForLocalScripts(context);
        LocalScripts::initializeSelfPackage(context);
        return {
            { "openmw.animation", packageFromStack<pushAnimationPackage>(context) },
            { "openmw.core", packageFromStack<pushCorePackage>(context) },
            { "openmw.types", packageFromStack<pushTypesPackage>(context) },
            { "openmw.nearby", packageFromStack<pushNearbyPackage>(context) },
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
            { "openmw.ambient", packageFromStack<pushAmbientPackage>(context) },
            { "openmw.camera", std::move(camera) },
            { "openmw.debug", std::move(debug) },
            { "openmw.input", packageFromStack<pushInputPackage>(context) },
            { "openmw.postprocessing", packageFromStack<pushPostprocessingPackage>(context) },
            { "openmw.ui", packageFromStack<pushUserInterfacePackage>(context) },
        };
    }

    Packages initMenuPackages(const Context& context)
    {
        return {
            { "openmw.core", packageFromStack<pushCorePackage>(context) },
            { "openmw.ambient", packageFromStack<pushAmbientPackage>(context) },
            { "openmw.ui", packageFromStack<pushUserInterfacePackage>(context) },
            { "openmw.menu", packageFromStack<pushMenuPackage>(context) },
            { "openmw.input", packageFromStack<pushInputPackage>(context) },
        };
    }

    Packages initLoadPackages(const Context& context)
    {
        return {
            { "openmw.core", packageFromStack<pushCorePackage>(context) },
            { "openmw.content", packageFromStack<pushContentPackage>(context) },
        };
    }
}
