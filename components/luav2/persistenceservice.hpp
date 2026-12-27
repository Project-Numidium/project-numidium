#pragma once

#include "runtime.hpp"

namespace LuaV2
{
    class WorldBindings;
    void registerPersistence(Runtime& runtime, WorldBindings& view, Role role);
}
