#ifndef NUMIDIUM_COMPONENTS_PHYSICS_CAST_HPP
#define NUMIDIUM_COMPONENTS_PHYSICS_CAST_HPP

#include "query.hpp"

#include <BulletCollision/CollisionDispatch/btCollisionWorld.h>
#include <BulletCollision/CollisionShapes/btCapsuleShape.h>
#include <BulletCollision/CollisionShapes/btCylinderShape.h>
#include <BulletCollision/CollisionShapes/btSphereShape.h>

#include <cmath>
#include <stdexcept>

namespace Physics
{
    inline btVector3 toBullet(Point point)
    {
        return { point.mX, point.mY, point.mZ };
    }

    inline Point fromBullet(const btVector3& vector)
    {
        return { static_cast<float>(vector.x()), static_cast<float>(vector.y()), static_cast<float>(vector.z()) };
    }

    using CollisionFilter = std::function<bool(const btCollisionObject&)>;

    template <class Callback>
    class Filtered : public Callback
    {
    public:
        using Callback::Callback;
        const BodyFilter* mFilter = nullptr;
        const CollisionFilter* mCollisionFilter = nullptr;

        bool needsCollision(btBroadphaseProxy* proxy) const override
        {
            if (!Callback::needsCollision(proxy))
                return false;
            const auto* body = static_cast<const btCollisionObject*>(proxy->m_clientObject);
            if (mCollisionFilter && !(*mCollisionFilter)(*body))
                return false;
            return !mFilter || !*mFilter || (*mFilter)(static_cast<std::uint32_t>(body->getUserIndex()));
        }
    };

    class Overlap final : public Filtered<btCollisionWorld::ContactResultCallback>
    {
    public:
        bool mFound = false;

        btScalar addSingleResult(btManifoldPoint& contact, const btCollisionObjectWrapper*, int, int,
            const btCollisionObjectWrapper*, int, int) override
        {
            if (contact.getDistance() <= 0)
                mFound = true;
            return 0;
        }
    };

    // Also used with Numidium's synchronized physics scheduler in a private game.
    template <class World>
    std::optional<Hit> cast(World& world, const Query& query, int mask,
        const CollisionFilter* filter = nullptr, const btCollisionObject** closest = nullptr)
    {
        const auto from = toBullet(query.mFrom);
        const auto to = toBullet(query.mTo);
        const auto radius = query.mRadius;
        const auto height = query.mHeight;
        if (!(from.length2() <= 1e16f && to.length2() <= 1e16f && radius >= 0 && radius <= 1e5f && height >= 0
                && height <= 2e5f && (height == 0 || (radius > 0 && height >= 2 * radius))))
            throw std::invalid_argument("Invalid physics query dimensions or coordinates");
        if (query.mOverlap)
        {
            if (radius == 0 || height < 2 * radius)
                throw std::invalid_argument("Invalid overlap capsule");
            btCapsuleShapeZ capsule(radius, height - 2 * radius);
            btCylinderShapeZ cylinder({ radius, radius, height * 0.5f });
            btCollisionObject object;
            if (query.mCylinder)
                object.setCollisionShape(&cylinder);
            else
                object.setCollisionShape(&capsule);
            object.setWorldTransform(btTransform(btQuaternion::getIdentity(), from));
            Overlap overlap;
            overlap.mFilter = query.mFilter;
            overlap.mCollisionFilter = filter;
            overlap.m_collisionFilterMask = mask;
            overlap.m_collisionFilterGroup = 0xff;
            world.contactTest(&object, overlap);
            if (overlap.mFound)
                return Hit{};
            return {};
        }
        if (from == to)
            return {};

        if (radius == 0)
        {
            Filtered<btCollisionWorld::ClosestRayResultCallback> hit(from, to);
            hit.mFilter = query.mFilter;
            hit.mCollisionFilter = filter;
            hit.m_collisionFilterMask = mask;
            hit.m_collisionFilterGroup = 0xff;
            world.rayTest(from, to, hit);
            if (!hit.hasHit())
                return {};
            if (closest)
                *closest = hit.m_collisionObject;
            return Hit{ fromBullet(hit.m_hitPointWorld), fromBullet(hit.m_hitNormalWorld),
                static_cast<float>(hit.m_closestHitFraction),
                static_cast<std::uint32_t>(hit.m_collisionObject->getUserIndex()) };
        }

        Filtered<btCollisionWorld::ClosestConvexResultCallback> hit(from, to);
        hit.mFilter = query.mFilter;
        hit.mCollisionFilter = filter;
        hit.m_collisionFilterMask = mask;
        hit.m_collisionFilterGroup = 0xff;
        const auto sweep = [&](const btConvexShape& shape) {
            world.convexSweepTest(&shape, btTransform(btQuaternion::getIdentity(), from),
                btTransform(btQuaternion::getIdentity(), to), hit);
        };
        if (query.mCylinder)
            sweep(btCylinderShapeZ({ radius, radius, height * 0.5f }));
        else if (height > 2 * radius)
            sweep(btCapsuleShapeZ(radius, height - 2 * radius));
        else
            sweep(btSphereShape(radius));
        if (!hit.hasHit())
            return {};
        if (closest)
            *closest = hit.m_hitCollisionObject;
        return Hit{ fromBullet(hit.m_hitPointWorld), fromBullet(hit.m_hitNormalWorld),
            static_cast<float>(hit.m_closestHitFraction),
            static_cast<std::uint32_t>(hit.m_hitCollisionObject->getUserIndex()) };
    }
}
#endif
