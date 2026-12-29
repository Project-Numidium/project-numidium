#ifndef NUMIDIUM_COMPONENTS_PHYSICS_NAVIGATIONLOADER_HPP
#define NUMIDIUM_COMPONENTS_PHYSICS_NAVIGATIONLOADER_HPP

#include "navigation.hpp"
#include <glm/mat4x4.hpp>

#include <components/esm/position.hpp>
#include <components/vfs/pathutil.hpp>

namespace Resource
{
    class NifFileManager;
}
namespace VFS
{
    class Manager;
}

namespace Physics
{
    struct NavigationObject
    {
        NavigationInstance mInstance;
        glm::dmat4 mPose;
    };

    using NavigationLoader = std::function<NavigationObject(VFS::Path::NormalizedView, const ESM::Position&, float)>;

    NavigationLoader makeNavigationLoader(const VFS::Manager& vfs, Resource::NifFileManager& nifFileManager, double expiryDelay);
}
#endif
