#include "navigationloader.hpp"

#include <components/misc/convert.hpp>
#include <components/resource/collisionshapeinstance.hpp>
#include <components/resource/collisionshapemanager.hpp>
#include <components/resource/scenemanager.hpp>

namespace Physics
{
    NavigationLoader makeNavigationLoader(const VFS::Manager& vfs, Resource::SceneManager& sceneManager,
        Resource::NifFileManager& nifFileManager, double expiryDelay)
    {
        auto cache = std::make_shared<Resource::CollisionShapeManager>(
            &vfs, nifFileManager, expiryDelay, [&sceneManager](VFS::Path::NormalizedView name) {
                osg::ref_ptr<const osg::Node> node(sceneManager.getTemplate(name));
                return Resource::loadSceneCollision(*const_cast<osg::Node*>(node.get()), name);
            });
        return [cache](VFS::Path::NormalizedView path, const ESM::Position& position, float scale) -> NavigationObject {
            auto shape = cache->getShape(path);
            if (!shape || !shape->hasCollision() || shape->mVisualCollisionType != Resource::VisualCollisionType::None)
                return {};

            auto instance = std::make_shared<Resource::CollisionShapeInstance>(std::move(shape));
            instance->setScale(scale);
            osg::Matrixd pose(Misc::Convert::makeOsgQuat(position));
            pose.setTrans(position.asVec3());
            return { Resource::CollisionShapeInstance::navigation(instance), pose };
        };
    }
}
