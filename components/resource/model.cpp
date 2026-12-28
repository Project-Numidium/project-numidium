#include "model.hpp"

#include <components/misc/pathhelpers.hpp>
#include <components/vfs/manager.hpp>

#include <stdexcept>

namespace Resource
{
    Model readModel(
        VFS::Path::NormalizedView path, const VFS::Manager& vfs, NifFileManager& nifs, SptFileManager& trees)
    {
        const auto ext = Misc::getFileExtension(path.value());
        if (ext == "nif")
            return nifs.get(path);
        if (ext == "spt")
            return trees.get(path);
        if (ext == "dae")
            return Asset::readCollada(path.value(), *vfs.get(path));
        if (Misc::isLegacySceneExtension(ext))
            throw std::runtime_error("Unsupported OpenSceneGraph model. Convert the mesh to NIF or Collada");
        throw std::runtime_error("Unsupported model format: " + std::string(ext));
    }
}
