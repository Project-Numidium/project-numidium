#ifndef NUMIDIUM_COMPONENTS_PHYSICS_NAVIGATIONLOADER_HPP
#define NUMIDIUM_COMPONENTS_PHYSICS_NAVIGATIONLOADER_HPP

#include <osg/Matrixd>

#include "navigation.hpp"

#include <components/esm/position.hpp>
#include <components/vfs/pathutil.hpp>

namespace Resource
{
    class SceneManager;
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
        osg::Matrixd mPose;
    };

    using NavigationLoader = std::function<NavigationObject(VFS::Path::NormalizedView, const ESM::Position&, float)>;

    NavigationLoader makeNavigationLoader(const VFS::Manager& vfs, Resource::SceneManager& sceneManager,
        Resource::NifFileManager& nifFileManager, double expiryDelay);
}
#endif
