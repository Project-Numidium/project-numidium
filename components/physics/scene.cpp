#include "scene.hpp"

#include "cast.hpp"
#include <components/navigation/navigator.hpp>
#include <components/detournavigator/recastmeshbuilder.hpp>

#include <components/resource/bulletshape.hpp>

#include <BulletCollision/BroadphaseCollision/btDbvtBroadphase.h>
#include <BulletCollision/CollisionDispatch/btCollisionDispatcher.h>
#include <BulletCollision/CollisionDispatch/btDefaultCollisionConfiguration.h>

#include <algorithm>
#include <map>

namespace Physics
{
    namespace
    {
        btTransform toTransform(const Transform& pose)
        {
            const auto& r = pose.mRotation;
            const btQuaternion rotation(r[0], r[1], r[2], r[3]);
            const auto position = toBullet(pose.mPosition);
            if (!(position.length2() <= 1e16f && std::abs(rotation.length2() - 1) < 0.001f))
                throw std::invalid_argument("Invalid collision transform");
            return btTransform(rotation, position);
        }
    }

    Transform interpolate(const Transform& from, const Transform& to, float progress)
    {
        if (progress <= 0)
            return from;
        if (progress >= 1)
            return to;

        const auto start = toTransform(from);
        const auto end = toTransform(to);
        const auto position = start.getOrigin().lerp(end.getOrigin(), progress);
        const auto rotation = start.getRotation().slerp(end.getRotation(), progress);
        return { fromBullet(position),
            { static_cast<float>(rotation.x()), static_cast<float>(rotation.y()), static_cast<float>(rotation.z()),
                static_cast<float>(rotation.w()) } };
    }

    struct Scene::Impl
    {
        struct Instance
        {
            std::shared_ptr<Resource::BulletShapeInstance> mShape;
            btCollisionObject mObject;
            std::unique_ptr<btTransform> mNavigationPose;
            std::optional<std::shared_ptr<const Resource::BulletShape>> mInteractionMesh;
        };

        btDefaultCollisionConfiguration mConfig;
        btCollisionDispatcher mDispatcher{ &mConfig };
        btDbvtBroadphase mBroadphase;
        btCollisionWorld mWorld{ &mDispatcher, &mBroadphase, &mConfig };
        std::map<std::uint32_t, Instance> mBodies;
        InteractionMeshLoader mLoadMesh;

        // A movement hull may span openings such as shelves. Refine only actual blockers.
        bool blocksInteraction(Instance& body, const btVector3& start, const btVector3& end)
        {
            if (!mLoadMesh)
                return true;
            if (!body.mInteractionMesh)
            {
                auto mesh = mLoadMesh(*body.mShape->getSource());
                const auto& scale = body.mObject.getCollisionShape()->getLocalScaling();
                if (mesh && scale != btVector3(1, 1, 1))
                {
                    // Only scaled placements need a wrapper. Its triangle data stays shared.
                    auto instance = Resource::makeInstance(std::move(mesh));
                    instance->setLocalScaling(scale);
                    mesh = std::move(instance);
                }
                body.mInteractionMesh = std::move(mesh);
            }
            const auto& mesh = *body.mInteractionMesh;
            if (!mesh)
                return true;

            btCollisionWorld::ClosestRayResultCallback ray(start, end);
            btCollisionWorld::rayTestSingle(btTransform(btQuaternion::getIdentity(), start),
                btTransform(btQuaternion::getIdentity(), end), &body.mObject, mesh->mCollisionShape.get(),
                body.mObject.getWorldTransform(), ray);
            return ray.hasHit();
        }

        const btCollisionObject* interactionHit(
            const btVector3& start, const btVector3& end, std::uint32_t target, const BodyFilter& filter)
        {
            std::vector<std::uint32_t> clear;
            const BodyFilter remaining = [&](std::uint32_t id) {
                return (!filter || filter(id)) && std::ranges::find(clear, id) == clear.end();
            };
            for (;;)
            {
                Filtered<btCollisionWorld::ClosestRayResultCallback> ray(start, end);
                ray.mFilter = &remaining;
                mWorld.rayTest(start, end, ray);
                if (!ray.hasHit())
                    return nullptr;
                const auto id = static_cast<std::uint32_t>(ray.m_collisionObject->getUserIndex());
                if (id == target || blocksInteraction(mBodies.at(id), start, end))
                    return ray.m_collisionObject;
                // Keep checking for a real wall behind the opening.
                clear.push_back(id);
            }
        }

        std::map<std::pair<float, float>, std::shared_ptr<const Navigation::Navigator>> mNavigation;
        std::shared_ptr<const ESM::Pathgrid> mGrid;
        std::vector<std::shared_ptr<const ESM::Pathgrid>> mNeighbours;

        std::shared_ptr<DetourNavigator::RecastMesh> buildMesh(const DetourNavigator::TileBounds& bounds) const
        {
            DetourNavigator::RecastMeshBuilder builder(bounds);
            for (const auto& [id, instance] : mBodies)
            {
                const auto& object = instance.mObject;
                if (!object.getBroadphaseHandle())
                    continue;
                const auto& shape = *object.getCollisionShape();
                const auto& transform = instance.mNavigationPose ? *instance.mNavigationPose : object.getWorldTransform();
                if (getIntersection(bounds, DetourNavigator::makeObjectTileBounds(shape, transform)))
                    builder.addObject(shape, transform, DetourNavigator::AreaType_ground, {}, {});
            }
            return std::move(builder).create({});
        }

        ~Impl()
        {
            for (auto& [id, instance] : mBodies)
                if (instance.mObject.getBroadphaseHandle())
                    mWorld.removeCollisionObject(&instance.mObject);
        }
    };

    Scene::Scene(const Geometry& geometry, std::shared_ptr<const ESM::Pathgrid> grid,
        std::vector<std::shared_ptr<const ESM::Pathgrid>> neighbours, InteractionMeshLoader loadMesh)
        : mImpl(std::make_shared<Impl>())
    {
        mImpl->mLoadMesh = std::move(loadMesh);
        mImpl->mGrid = std::move(grid);
        mImpl->mNeighbours = std::move(neighbours);
        for (const auto& body : geometry)
        {
            if (!body.mShape || !body.mShape->mCollisionShape || !(body.mScale > 0 && body.mScale <= 1e4f))
                throw std::invalid_argument("Invalid collision shape or scale");
            auto [it, inserted] = mImpl->mBodies.try_emplace(body.mId);
            if (!inserted)
                throw std::invalid_argument("Duplicate collision body");
            auto& instance = it->second;
            instance.mShape = Resource::makeInstance(body.mShape);
            instance.mShape->setLocalScaling({ body.mScale, body.mScale, body.mScale });
            instance.mObject.setUserIndex(static_cast<int>(body.mId));
            instance.mObject.setCollisionShape(instance.mShape->mCollisionShape.get());
            instance.mObject.setWorldTransform(toTransform(body.mTransform));
            mImpl->mWorld.addCollisionObject(&instance.mObject);
        }
    }

    Scene::~Scene() = default;

    std::optional<Hit> Scene::cast(const Query& query) const
    {
        return Physics::cast(mImpl->mWorld, query, btBroadphaseProxy::AllFilter);
    }

    std::optional<bool> Scene::canReachBody(Point eyes, std::uint32_t target, float distance,
        const BodyFilter& filter, std::optional<Point> hit, float margin) const
    {
        const auto body = mImpl->mBodies.find(target);
        if (body == mImpl->mBodies.end())
            return std::nullopt;
        auto& object = body->second.mObject;
        if (!object.getBroadphaseHandle() || !(distance > 0))
            return false;

        // Trace to the same part of the door as the crosshair. A sphere contact may instead
        // select a point under the frame or behind a railing. The first hit must be this body.
        if (hit)
        {
            const auto start = toBullet(eyes);
            const auto offset = toBullet(*hit) - start;
            const auto length = offset.length();
            if (length > 0.001f && length <= distance + margin)
            {
                const auto end = start + offset * (std::min<btScalar>(distance + margin, length + margin) / length);
                if (mImpl->interactionHit(start, end, target, filter) == &object)
                    return true;
            }
        }

        // Test the actual mesh. A door's pivot may be well outside the part under the crosshair.
        struct ReachableSurface final : btCollisionWorld::ContactResultCallback
        {
            ReachableSurface(const Scene& scene, Point origin, const btCollisionObject& object, std::uint32_t id,
                const BodyFilter& filter)
                : mScene(scene)
                , mOrigin(origin)
                , mTarget(object)
                , mId(id)
                , mFilter(filter)
            {
            }

            btScalar addSingleResult(btManifoldPoint& contact, const btCollisionObjectWrapper* first, int, int,
                const btCollisionObjectWrapper*, int, int) override
            {
                if (!mVisible && contact.getDistance() <= 0)
                {
                    const auto& point = first->getCollisionObject() == &mTarget
                        ? contact.getPositionWorldOnA() : contact.getPositionWorldOnB();
                    mVisible = mScene.hasInteractionLineOfSight(mOrigin, fromBullet(point), mId, mFilter);
                }
                return 0;
            }

            const Scene& mScene;
            Point mOrigin;
            const btCollisionObject& mTarget;
            std::uint32_t mId;
            const BodyFilter& mFilter;
            bool mVisible = false;
        };

        btSphereShape sphere(distance);
        btCollisionObject reach;
        reach.setCollisionShape(&sphere);
        reach.setWorldTransform(btTransform(btQuaternion::getIdentity(), toBullet(eyes)));
        ReachableSurface surface(*this, eyes, object, target, filter);
        mImpl->mWorld.contactPairTest(&reach, &object, surface);
        return surface.mVisible;
    }

    bool Scene::hasInteractionLineOfSight(Point from, Point to, std::uint32_t target, const BodyFilter& filter) const
    {
        const auto* hit = mImpl->interactionHit(toBullet(from), toBullet(to), target, filter);
        return !hit || static_cast<std::uint32_t>(hit->getUserIndex()) == target;
    }

    bool Scene::hasLineOfSight(Point from, Point to, std::uint32_t target, const BodyFilter& filter) const
    {
        const auto start = toBullet(from);
        const auto end = toBullet(to);
        Filtered<btCollisionWorld::ClosestRayResultCallback> ray(start, end);
        ray.mFilter = &filter;
        mImpl->mWorld.rayTest(start, end, ray);
        const auto body = mImpl->mBodies.find(target);
        return !ray.hasHit() || (body != mImpl->mBodies.end() && ray.m_collisionObject == &body->second.mObject);
    }

    std::shared_ptr<const Navigation::Navigator> Scene::navigation(const CharacterSettings& shape)
    {
        auto& navigator = mImpl->mNavigation[{ shape.mRadius, shape.mHeight }];
        if (!navigator)
        {
            auto provider = [scene = std::weak_ptr(mImpl)](const DetourNavigator::TileBounds& bounds) {
                const auto impl = scene.lock();
                return impl ? impl->buildMesh(bounds) : nullptr;
            };
            navigator = std::make_shared<Navigation::Navigator>(provider, mImpl->mGrid, mImpl->mNeighbours, shape);
        }
        return navigator;
    }

    bool Scene::overlaps(std::uint32_t id, const Transform& transform, const Occupant& actor) const
    {
        const auto it = mImpl->mBodies.find(id);
        if (it == mImpl->mBodies.end() || !it->second.mObject.getBroadphaseHandle())
            return false;

        // Test a proposed pose without disturbing the live broadphase or the navigation mesh.
        const auto pose = toTransform(transform);
        auto* shape = it->second.mObject.getCollisionShape();
        btVector3 low, high;
        shape->getAabb(pose, low, high);
        const auto [radius, height] = actor.mBounds;
        const btVector3 half(radius, radius, height / 2);
        const auto center = toBullet(actor.mFeet) + btVector3(0, 0, height / 2);
        if (!TestAabbAgainstAabb2(low, high, center - half, center + half))
            return false;

        btCollisionObject candidate;
        candidate.setCollisionShape(shape);
        candidate.setWorldTransform(pose);
        btCylinderShapeZ cylinder(half);
        btCollisionObject occupant;
        occupant.setCollisionShape(&cylinder);
        occupant.setWorldTransform(btTransform(btQuaternion::getIdentity(), center));
        Overlap overlap;
        mImpl->mWorld.contactPairTest(&candidate, &occupant, overlap);
        return overlap.mFound;
    }

    void Scene::setTransform(std::uint32_t id, const Transform& transform, bool settled)
    {
        const auto it = mImpl->mBodies.find(id);
        if (it == mImpl->mBodies.end())
            return;
        auto& object = it->second.mObject;
        auto& navigationPose = it->second.mNavigationPose;
        if (settled)
            navigationPose.reset();
        else if (!navigationPose)
            navigationPose = std::make_unique<btTransform>(object.getWorldTransform());

        object.setWorldTransform(toTransform(transform));
        if (object.getBroadphaseHandle())
        {
            if (settled)
                mImpl->mNavigation.clear();
            mImpl->mWorld.updateSingleAabb(&object);
        }
    }

    void Scene::setEnabled(std::uint32_t id, bool enabled)
    {
        const auto it = mImpl->mBodies.find(id);
        if (it == mImpl->mBodies.end())
            return;
        auto& object = it->second.mObject;
        if (enabled == (object.getBroadphaseHandle() != nullptr))
            return;

        if (enabled)
            mImpl->mWorld.addCollisionObject(&object);
        else
            mImpl->mWorld.removeCollisionObject(&object);
        mImpl->mNavigation.clear();
    }

    void Scene::remove(std::uint32_t id)
    {
        setEnabled(id, false);
        mImpl->mBodies.erase(id);
    }
}
