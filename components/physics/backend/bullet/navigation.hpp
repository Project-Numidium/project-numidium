#ifndef NUMIDIUM_COMPONENTS_PHYSICS_BACKEND_BULLET_NAVIGATION_HPP
#define NUMIDIUM_COMPONENTS_PHYSICS_BACKEND_BULLET_NAVIGATION_HPP

#include <components/physics/navigation.hpp>
#include <components/resource/bulletshape.hpp>

namespace Physics::Bullet
{
    osg::Matrixd navigationPose(const btTransform& transform);
    NavigationShape navigationShape(std::shared_ptr<const Resource::BulletShapeInstance> instance,
        const btCollisionShape& shape);
    NavigationInstance navigationInstance(const std::shared_ptr<const Resource::BulletShapeInstance>& instance);
}
#endif
