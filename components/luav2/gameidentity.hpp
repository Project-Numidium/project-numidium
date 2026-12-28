#ifndef NUMIDIUM_COMPONENTS_LUAV2_GAMEIDENTITY_H
#define NUMIDIUM_COMPONENTS_LUAV2_GAMEIDENTITY_H

#include <span>
#include <string>

namespace LuaV2
{
    // Accept logical filenames from either the current content or a saved manifest.
    std::string gameId(std::span<const std::string> files);
}

#endif
