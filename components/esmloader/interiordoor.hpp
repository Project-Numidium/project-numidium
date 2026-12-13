#ifndef OPENMW_COMPONENTS_ESMLOADER_INTERIORDOOR_H
#define OPENMW_COMPONENTS_ESMLOADER_INTERIORDOOR_H

#include <filesystem>
#include <span>
#include <string_view>

#include <components/esm/formid.hpp>

namespace EsmLoader
{
    ESM::FormId loadInteriorDoor(std::span<const std::filesystem::path> content, std::string_view cellName);
}

#endif
