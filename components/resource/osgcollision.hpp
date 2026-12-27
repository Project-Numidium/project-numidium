#ifndef NUMIDIUM_COMPONENTS_RESOURCE_OSGCOLLISION_HPP
#define NUMIDIUM_COMPONENTS_RESOURCE_OSGCOLLISION_HPP

#include "collisionshapemanager.hpp"

namespace osg
{
    class Node;
}

namespace Resource
{
    class SceneManager;

    // Fallback for non-NIF formats. The manager must outlive the returned loader.
    CollisionShapeManager::SceneLoader makeOsgCollisionLoader(SceneManager& sceneManager);
    std::shared_ptr<const CollisionShape> loadSceneCollision(osg::Node& node, VFS::Path::NormalizedView name);
}

#endif
