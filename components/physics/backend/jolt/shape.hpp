#ifndef NUMIDIUM_COMPONENTS_PHYSICS_BACKEND_JOLT_SHAPE_HPP
#define NUMIDIUM_COMPONENTS_PHYSICS_BACKEND_JOLT_SHAPE_HPP

#include <Jolt/Jolt.h>
#include <Jolt/Physics/Collision/Shape/Shape.h>

#include <components/resource/collisionshape.hpp>

namespace Physics::Jolt
{
    JPH::ShapeRefC buildShape(const Resource::CollisionShape& source);
    float cylinderConvexRadius(float radius, float height);
    JPH::ShapeRefC queryHull(const Query& query);
}
#endif
