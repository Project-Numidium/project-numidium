#pragma once

#include <components/lua/binding.hpp>

namespace LuaV2
{
    class Runtime;
    class WorldBindings;
    enum class Role;

    LuaUtil::Binding::RegistryRef registerWeatherService(Runtime& runtime, WorldBindings& view, Role role);
}
