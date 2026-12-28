#ifndef NUMIDIUM_COMPONENTS_RESOURCE_MODEL_HPP
#define NUMIDIUM_COMPONENTS_RESOURCE_MODEL_HPP

#include "niffilemanager.hpp"
#include "sptfilemanager.hpp"

#include <components/asset/collada.hpp>

#include <variant>

namespace Resource
{
    // Parsed assets own their records. A scene, collision mesh or offline tool may consume them independently.
    using Model = std::variant<Nif::NIFFilePtr, Spt::SPTFilePtr, Asset::Collada>;

    Model readModel(
        VFS::Path::NormalizedView path, const VFS::Manager& vfs, NifFileManager& nifs, SptFileManager& trees);
}

#endif
