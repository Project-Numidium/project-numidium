#ifndef MWLUA_LUABINDINGS_H
#define MWLUA_LUABINDINGS_H

#include <components/lua/binding.hpp>

#include <map>
#include <memory>
#include <string>

namespace MWLua
{
    struct Context;
    using Packages = std::map<std::string, std::shared_ptr<const LuaUtil::Binding::RegistryRef>>;

    // Initialize Lua packages that are available for all scripts.
    void initCommonPackages(const Context& context);

    // Initialize Lua packages that are available for global scripts (additionally to common packages).
    Packages initGlobalPackages(const Context& context);

    // Initialize Lua packages that are available for local scripts (additionally to common packages).
    Packages initLocalPackages(const Context& context);

    // Initialize Lua packages that are available only for local scripts on the player (additionally to common and local
    // packages).
    Packages initPlayerPackages(const Context& context);

    // Initialize Lua packages that are available only for menu scripts (additionally to common packages).
    Packages initMenuPackages(const Context& context);

    // Initialize Lua packages that are available for load scripts (in addition to common packages).
    Packages initLoadPackages(const Context& context);
}

#endif // MWLUA_LUABINDINGS_H
