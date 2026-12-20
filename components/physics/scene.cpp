#include "scene.hpp"

#include "cast.hpp"
#include <components/navigation/navigator.hpp>
#include <components/detournavigator/recastmeshbuilder.hpp>

#include <components/resource/bulletshape.hpp>
#include <components/nifbullet/bulletnifloader.hpp>
#include "backend/bullet/navigation.hpp"
#include "worldqueries.hpp"

#include <BulletCollision/BroadphaseCollision/btDbvtBroadphase.h>
#include <BulletCollision/CollisionDispatch/btCollisionDispatcher.h>
#include <BulletCollision/CollisionDispatch/btDefaultCollisionConfiguration.h>

#include <BulletCollision/CollisionShapes/btBoxShape.h>

#include <algorithm>
#include <type_traits>
#include <atomic>
#include <limits>
#include <map>

namespace Physics
{
    std::uint64_t allocateBodyGeneration()
    {
        static std::atomic<std::uint64_t> next{ 1 };
        auto value = next.load(std::memory_order_relaxed);
        do
        {
            if (value == 0)
                throw std::overflow_error("Physics scene generations exhausted");
        } while (!next.compare_exchange_weak(value, value + 1, std::memory_order_relaxed));
        return value;
    }

    namespace
    {
        btVector3 validateCenter(Point point)
        {
            const auto center = toBullet(point);
            if (!(center.length2() <= 1e16f))
                throw std::invalid_argument("Invalid query center");
            return center;
        }

        template <class Callback>
        void withHull(const QueryShape& shape, Callback callback)
        {
            std::visit([&](const auto& value) {
                using T = std::decay_t<decltype(value)>;
                if constexpr (std::is_same_v<T, Box>)
                {
                    const auto extent = toBullet(value.mHalfExtents);
                    for (int i = 0; i < 3; ++i)
                        if (!(extent[i] > 0 && extent[i] <= 1e5f))
                            throw std::invalid_argument("Invalid box extents");
                    btBoxShape hull(extent);
                    callback(hull);
                }
                else
                {
                    const auto radius = value.mRadius;
                    if (!(radius > 0 && radius <= 1e5f))
                        throw std::invalid_argument("Invalid hull radius");
                    if constexpr (std::is_same_v<T, Sphere>)
                    {
                        btSphereShape hull(radius);
                        callback(hull);
                    }
                    else
                    {
                        const auto height = value.mHeight;
                        if (!(height >= 2 * radius && height <= 2e5f))
                            throw std::invalid_argument("Invalid hull height");
                        if constexpr (std::is_same_v<T, Cylinder>)
                        {
                            btCylinderShapeZ hull({ radius, radius, height * 0.5f });
                            callback(hull);
                        }
                        else if (height == 2 * radius)
                        {
                            btSphereShape hull(radius);
                            callback(hull);
                        }
                        else
                        {
                            btCapsuleShapeZ hull(radius, height - 2 * radius);
                            callback(hull);
                        }
                    }
                }
            }, shape);
        }

        Query hullQuery(Point from, Point to, const QueryShape& shape, const BodyFilter& accepts)
        {
            Query query{ from, to };
            query.mFilter = &accepts;
            std::visit([&](const auto& value) {
                using T = std::decay_t<decltype(value)>;
                if constexpr (std::is_same_v<T, Box>)
                {
                    const auto e = value.mHalfExtents;
                    for (float extent : { e.mX, e.mY, e.mZ })
                        if (!(extent > 0 && extent <= 1e5f))
                            throw std::invalid_argument("Invalid box extents");
                }
                else
                {
                    query.mRadius = value.mRadius;
                    if (!(query.mRadius > 0 && query.mRadius <= 1e5f))
                        throw std::invalid_argument("Invalid hull radius");
                    if constexpr (!std::is_same_v<T, Sphere>)
                    {
                        query.mHeight = value.mHeight;
                        query.mCylinder = std::is_same_v<T, Cylinder>;
                        if (!(query.mHeight >= 2 * query.mRadius && query.mHeight <= 2e5f))
                            throw std::invalid_argument("Invalid hull height");
                    }
                }
            }, shape);
            return query;
        }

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
            BodyHandle mHandle;
            BodyHandle mQueryBody;
            BodyHandle mVisualBody;
            // The content cache is weak. Keep the neutral mesh alive for the placement's lifetime.
            std::shared_ptr<const Resource::CollisionShape> mVisualSource;
            Transform mPose;
            float mScale = 1;
            NavigationShape mNavigation;
            Layer mLayer = Layer::World;
            std::unique_ptr<btTransform> mNavigationPose;
            std::optional<std::shared_ptr<const Resource::BulletShape>> mInteractionMesh;
        };

        btDefaultCollisionConfiguration mConfig;
        btCollisionDispatcher mDispatcher{ &mConfig };
        btDbvtBroadphase mBroadphase;
        btCollisionWorld mWorld{ &mDispatcher, &mBroadphase, &mConfig };
        std::map<std::uint32_t, Instance> mBodies;
        std::unique_ptr<WorldQueries> mQueries = WorldQueries::create("server");
        std::unique_ptr<WorldQueries> mVisual;
        // Slots are append-only for a scene lifetime. Removal never makes a stale handle valid again.
        const std::uint64_t mGeneration = allocateBodyGeneration();
        std::vector<std::uint32_t> mPlacements;
        InteractionMeshLoader mLoadMesh;

        WorldQueries& visual()
        {
            if (!mLoadMesh)
                return *mQueries;
            if (!mVisual)
                mVisual = WorldQueries::create("interaction");
            return *mVisual;
        }

        // Resolve only ray candidates. Loading a whole exterior cell's detail meshes
        // on the first interaction would defeat the content cache's lazy contract.
        void prepareVisual(std::uint32_t id)
        {
            if (!mLoadMesh)
                return;
            auto& instance = mBodies.at(id);
            if (instance.mVisualBody)
                return;
            const auto& source = instance.mShape->mGeometry;
            instance.mVisualSource = mLoadMesh(*source);
            const auto& mesh = instance.mVisualSource;
            const auto& geometry = mesh && mesh->hasCollision() ? mesh : source;
            instance.mVisualBody = visual().add(id, *geometry, instance.mPose, instance.mScale, instance.mLayer);
        }

        // A native source holds its immutable geometry alive. Placements share the acceleration structure,
        // but get independent scale and animated child transforms.
        std::map<const Resource::CollisionShape*, std::weak_ptr<const Resource::BulletShape>> mNative;

        std::shared_ptr<const Resource::BulletShape> build(const std::shared_ptr<const Resource::CollisionShape>& source)
        {
            if (!source)
                return {};
            auto& entry = mNative[source.get()];
            if (auto cached = entry.lock())
                return cached;
            auto native = NifBullet::buildShape(source);
            entry = native;
            return native;
        }

        // A movement hull may span openings such as shelves. Refine only actual blockers.
        const btCollisionShape* interactionShape(Instance& body)
        {
            if (!mLoadMesh)
                return body.mObject.getCollisionShape();
            if (!body.mInteractionMesh)
            {
                auto mesh = build(mLoadMesh(*body.mShape->mGeometry));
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
            return mesh ? mesh->mCollisionShape.get() : body.mObject.getCollisionShape();
        }

        bool blocksInteraction(Instance& body, const btVector3& start, const btVector3& end)
        {
            const auto* shape = interactionShape(body);
            if (shape == body.mObject.getCollisionShape())
                return true;

            btCollisionWorld::ClosestRayResultCallback ray(start, end);
            btCollisionWorld::rayTestSingle(btTransform(btQuaternion::getIdentity(), start),
                btTransform(btQuaternion::getIdentity(), end), &body.mObject, shape,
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
                if (mQueries)
                {
                    Query query{ fromBullet(start), fromBullet(end) };
                    query.mFilter = &remaining;
                    auto hit = mQueries->cast(query);
                    if (!hit)
                        return nullptr;
                    const auto id = hit->mBodyId.value();
                    const BodyFilter only = [id](std::uint32_t other) { return other == id; };
                    query.mFilter = &only;
                    if (id == target || !mLoadMesh)
                        return &mBodies.at(id).mObject;
                    prepareVisual(id);
                    if (visual().cast(query))
                        return &mBodies.at(id).mObject;
                    clear.push_back(id);
                    continue;
                }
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
                const auto pose = Bullet::navigationPose(
                    instance.mNavigationPose ? *instance.mNavigationPose : object.getWorldTransform());
                if (getIntersection(bounds, DetourNavigator::makeObjectTileBounds(instance.mNavigation, pose)))
                    builder.addObject(instance.mNavigation, pose, DetourNavigator::AreaType_ground, {});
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
        if (geometry.size() > std::numeric_limits<std::uint32_t>::max())
            throw std::length_error("Too many collision bodies");
        mImpl->mPlacements.reserve(geometry.size());
        mImpl->mLoadMesh = std::move(loadMesh);
        mImpl->mGrid = std::move(grid);
        mImpl->mNeighbours = std::move(neighbours);
        for (const auto& body : geometry)
        {
            if (!body.mShape || !body.mShape->hasCollision() || !(body.mScale > 0 && body.mScale <= 1e4f))
                throw std::invalid_argument("Invalid collision shape or scale");
            auto [it, inserted] = mImpl->mBodies.try_emplace(body.mId);
            if (!inserted)
                throw std::invalid_argument("Duplicate collision body");
            auto& instance = it->second;
            instance.mHandle = { static_cast<std::uint32_t>(mImpl->mPlacements.size()), mImpl->mGeneration };
            mImpl->mPlacements.push_back(body.mId);
            instance.mLayer = body.mLayer;
            instance.mShape = Resource::makeInstance(mImpl->build(body.mShape));
            instance.mShape->setLocalScaling({ body.mScale, body.mScale, body.mScale });
            instance.mObject.setUserIndex(static_cast<int>(body.mId));
            instance.mObject.setCollisionShape(instance.mShape->mCollisionShape.get());
            instance.mNavigation = Bullet::navigationShape(instance.mShape, *instance.mObject.getCollisionShape());
            instance.mObject.setWorldTransform(toTransform(body.mTransform));
            mImpl->mWorld.addCollisionObject(&instance.mObject);
            if (mImpl->mQueries)
            {
                instance.mPose = body.mTransform;
                instance.mScale = body.mScale;
                instance.mQueryBody = mImpl->mQueries->add(
                    body.mId, *body.mShape, body.mTransform, body.mScale, body.mLayer);
            }
        }
    }

    Scene::~Scene() = default;

    BodyHandle Scene::handle(std::uint32_t placement) const
    {
        const auto it = mImpl->mBodies.find(placement);
        return it == mImpl->mBodies.end() ? BodyHandle{} : it->second.mHandle;
    }

    std::optional<std::uint32_t> Scene::placement(BodyHandle body) const
    {
        if (body.mGeneration != mImpl->mGeneration || body.mIndex >= mImpl->mPlacements.size())
            return {};
        const auto id = mImpl->mPlacements[body.mIndex];
        if (handle(id) != body)
            return {};
        return id;
    }

    std::optional<Hit> castActor(const Query& query, const Occupant& actor)
    {
        const auto [radius, height] = actor.mBounds;
        if (!(radius > 0 && height > 0))
            return {};
        const auto from = toBullet(query.mFrom);
        const auto to = toBullet(query.mTo);
        const btVector3 center = toBullet(actor.mFeet) + btVector3(0, 0, height * 0.5f);
        const float halfSegment = std::max(0.f, query.mHeight * 0.5f - query.mRadius);
        const btVector3 extent(radius + query.mRadius, radius + query.mRadius,
            height * 0.5f + halfSegment + query.mRadius);
        for (int i = 0; i < 3; ++i)
            if (btMin(from[i], to[i]) > center[i] + extent[i] || btMax(from[i], to[i]) < center[i] - extent[i])
                return {};

        // Bullet convex sweeps can miss an initial overlap. Resolve it before tracing the segment.
        const auto delta = from - center;
        const btVector3 horizontal(delta.x(), delta.y(), 0);
        const auto radial = horizontal.length();
        const auto vertical = btFabs(delta.z()) - height * 0.5f - halfSegment;
        const auto outside = btMax(radial - radius, btScalar(0));
        const auto above = btMax(vertical, btScalar(0));
        if (outside * outside + above * above <= query.mRadius * query.mRadius)
        {
            const auto side = radial > 0 ? horizontal / radial : btVector3(1, 0, 0);
            const btVector3 cap(0, 0, delta.z() < 0 ? -1 : 1);
            const auto normal = outside > 0 || above > 0 ? (side * outside + cap * above).normalized()
                : vertical > radial - radius ? cap : side;
            const auto point = center + side * btMin(radial, btScalar(radius))
                + cap * btClamped(btFabs(delta.z()) - halfSegment, btScalar(0), btScalar(height * 0.5f));
            return Hit{ fromBullet(point), fromBullet(normal), 0 };
        }
        if (from == to)
            return {};

        btCylinderShapeZ cylinder({ radius, radius, height * 0.5f });
        btCollisionObject body;
        body.setCollisionShape(&cylinder);
        body.setWorldTransform(btTransform(btQuaternion::getIdentity(), center));
        const btTransform start(btQuaternion::getIdentity(), from);
        const btTransform end(btQuaternion::getIdentity(), to);
        if (query.mRadius == 0)
        {
            btCollisionWorld::ClosestRayResultCallback hit(from, to);
            btCollisionWorld::rayTestSingle(start, end, &body, &cylinder, body.getWorldTransform(), hit);
            if (!hit.hasHit())
                return {};
            return Hit{ fromBullet(hit.m_hitPointWorld), fromBullet(hit.m_hitNormalWorld),
                static_cast<float>(hit.m_closestHitFraction) };
        }
        btCollisionWorld::ClosestConvexResultCallback hit(from, to);
        const auto sweep = [&](const btConvexShape& shape) {
            btCollisionWorld::objectQuerySingle(&shape, start, end, &body, &cylinder, body.getWorldTransform(), hit, 0);
        };
        if (halfSegment > 0)
            sweep(btCapsuleShapeZ(query.mRadius, 2 * halfSegment));
        else
            sweep(btSphereShape(query.mRadius));
        if (!hit.hasHit())
            return {};
        return Hit{ fromBullet(hit.m_hitPointWorld), fromBullet(hit.m_hitNormalWorld),
            static_cast<float>(hit.m_closestHitFraction) };
    }

    BodyFilter Scene::select(const QueryFilter& filter) const
    {
        if (filter.mMask == Layer::All && !filter.mIgnore)
            return filter.mAccept;
        return [this, &filter](std::uint32_t id) {
            const auto& body = mImpl->mBodies.at(id);
            return filter.accepts(body.mLayer, body.mHandle, id);
        };
    }

    std::optional<Hit> Scene::rayCast(Point from, Point to, const QueryFilter& filter, bool visual) const
    {
        validateCenter(from);
        validateCenter(to);
        const auto accepts = select(filter);
        return cast({ from, to, 0, 0, false, false, &accepts, visual });
    }

    std::optional<Hit> Scene::sphereCast(Point from, Point to, float radius, const QueryFilter& filter) const
    {
        return shapeCast(from, to, Sphere{ radius }, filter);
    }

    std::optional<Hit> Scene::capsuleCast(Point from, Point to, Capsule shape, const QueryFilter& filter) const
    {
        return shapeCast(from, to, shape, filter);
    }

    std::optional<Hit> Scene::cylinderCast(Point from, Point to, Cylinder shape, const QueryFilter& filter) const
    {
        return shapeCast(from, to, shape, filter);
    }

    std::optional<Hit> Scene::shapeCast(Point from, Point to, const QueryShape& shape, const QueryFilter& filter) const
    {
        const auto start = validateCenter(from);
        const auto end = validateCenter(to);
        const auto accepts = select(filter);
        if (mImpl->mQueries)
        {
            auto result = mImpl->mQueries->cast(hullQuery(from, to, shape, accepts), std::get_if<Box>(&shape));
            if (result)
                result->mBody = handle(result->mBodyId.value());
            return result;
        }
        Filtered<btCollisionWorld::ClosestConvexResultCallback> hit(start, end);
        hit.mFilter = &accepts;
        hit.m_collisionFilterGroup = 0xff;
        withHull(shape, [&](const btConvexShape& hull) {
            if (start != end)
                mImpl->mWorld.convexSweepTest(&hull, btTransform(btQuaternion::getIdentity(), start),
                    btTransform(btQuaternion::getIdentity(), end), hit);
        });
        if (!hit.hasHit())
            return {};
        const auto id = static_cast<std::uint32_t>(hit.m_hitCollisionObject->getUserIndex());
        return Hit{ fromBullet(hit.m_hitPointWorld), fromBullet(hit.m_hitNormalWorld),
            static_cast<float>(hit.m_closestHitFraction), id, handle(id) };
    }

    std::optional<Hit> Scene::findSupport(
        Point center, const QueryShape& shape, float distance, const QueryFilter& filter) const
    {
        if (!(distance >= 0 && std::isfinite(distance)))
            throw std::invalid_argument("Invalid support distance");
        auto below = center;
        below.mZ -= distance;
        return shapeCast(center, below, shape, filter);
    }

    Scene::LocalBounds Scene::localBounds(const std::shared_ptr<const Resource::CollisionShape>& shape)
    {
        if (!shape || !shape->hasCollision())
            throw std::invalid_argument("Missing collision geometry");
        const auto native = NifBullet::buildShape(shape);
        btVector3 low, high;
        native->mCollisionShape->getAabb(btTransform::getIdentity(), low, high);
        return { fromBullet((low + high) * 0.5f), fromBullet((high - low) * 0.5f), fromBullet(low) };
    }

    std::optional<Bounds> Scene::getBounds(BodyHandle body) const
    {
        const auto id = placement(body);
        if (!id)
            return {};
        const auto& instance = mImpl->mBodies.at(*id);
        if (mImpl->mQueries)
            return mImpl->mQueries->bounds(instance.mQueryBody);
        const auto& object = instance.mObject;
        btVector3 low, high;
        object.getCollisionShape()->getAabb(object.getWorldTransform(), low, high);
        return Bounds{ fromBullet(low), fromBullet(high) };
    }

    bool Scene::overlap(Point center, const QueryShape& shape, const QueryFilter& filter) const
    {
        return contacts(center, shape, filter, nullptr);
    }

    bool Scene::contactTest(Point center, const QueryShape& shape, BodyHandle body) const
    {
        const auto id = placement(body);
        if (!id)
            return false;
        QueryFilter filter;
        filter.mAccept = [&](std::uint32_t candidate) { return *id == candidate; };
        return overlap(center, shape, filter);
    }

    std::vector<Contact> Scene::getContacts(Point center, const QueryShape& shape, const QueryFilter& filter) const
    {
        std::vector<Contact> results;
        contacts(center, shape, filter, &results);
        return results;
    }

    bool Scene::contacts(
        Point center, const QueryShape& shape, const QueryFilter& filter, std::vector<Contact>* results) const
    {
        if (mImpl->mQueries)
        {
            const auto accept = select(filter);
            hullQuery(center, center, shape, accept);
            const auto contacts = mImpl->mQueries->contacts(center, shape, accept);
            if (results)
                for (auto contact : contacts)
                {
                    contact.mBody = handle(mImpl->mQueries->placement(contact.mBody));
                    results->push_back(contact);
                }
            return !contacts.empty();
        }
        struct Collector final : Filtered<btCollisionWorld::ContactResultCallback>
        {
            const Scene& mScene;
            const btCollisionObject& mProbe;
            std::vector<Contact>* mResults;
            bool mFound = false;

            Collector(const Scene& scene, const btCollisionObject& probe, std::vector<Contact>* output)
                : mScene(scene)
                , mProbe(probe)
                , mResults(output)
            {
            }

            btScalar addSingleResult(btManifoldPoint& point, const btCollisionObjectWrapper* a, int, int,
                const btCollisionObjectWrapper* b, int, int) override
            {
                if (point.getDistance() > 0)
                    return 0;
                mFound = true;
                if (mResults)
                {
                    const bool probeFirst = a->getCollisionObject() == &mProbe;
                    const auto* body = (probeFirst ? b : a)->getCollisionObject();
                    const auto id = static_cast<std::uint32_t>(body->getUserIndex());
                    const auto& surface = probeFirst ? point.getPositionWorldOnB() : point.getPositionWorldOnA();
                    const auto normal = probeFirst ? point.m_normalWorldOnB : -point.m_normalWorldOnB;
                    mResults->push_back({ mScene.handle(id), fromBullet(surface), fromBullet(normal),
                        static_cast<float>(-point.getDistance()) });
                }
                return 0;
            }
        };

        btCollisionObject probe;
        probe.setWorldTransform(btTransform(btQuaternion::getIdentity(), validateCenter(center)));
        const auto accepts = select(filter);
        Collector collector(*this, probe, results);
        collector.mFilter = &accepts;
        collector.m_collisionFilterGroup = 0xff;
        withHull(shape, [&](btConvexShape& hull) {
            probe.setCollisionShape(&hull);
            mImpl->mWorld.contactTest(&probe, collector);
        });
        return collector.mFound;
    }

    std::optional<Hit> Scene::cast(const Query& query) const
    {
        if (query.mVisual)
            return castInteraction(query.mFrom, query.mTo, query.mFilter ? *query.mFilter : BodyFilter{});
        auto hit = mImpl->mQueries ? mImpl->mQueries->cast(query)
            : Physics::cast(mImpl->mWorld, query, btBroadphaseProxy::AllFilter);
        if (hit && hit->mBodyId)
            hit->mBody = handle(*hit->mBodyId);
        return hit;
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

        if (mImpl->mQueries)
        {
            const BodyFilter only = [target](std::uint32_t id) { return target == id; };
            for (const auto& contact : mImpl->mQueries->contacts(eyes, Sphere{ distance }, only))
                if (hasInteractionLineOfSight(eyes, contact.mPosition, target, filter))
                    return true;
            return false;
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

    std::optional<Hit> Scene::castInteraction(Point from, Point to, const BodyFilter& filter) const
    {
        const auto start = toBullet(from);
        const auto end = toBullet(to);
        if (start == end)
            return {};

        if (mImpl->mQueries)
        {
            Query query{ from, to };
            auto ids = mImpl->mQueries->candidates(from, to);
            if (filter)
                std::erase_if(ids, [&](std::uint32_t id) { return !filter(id); });
            for (const auto id : ids)
                mImpl->prepareVisual(id);
            std::ranges::sort(ids);
            const BodyFilter accepted = [&](std::uint32_t id) { return std::ranges::binary_search(ids, id); };
            query.mFilter = &accepted;
            auto hit = mImpl->visual().cast(query);
            if (hit)
                hit->mBody = handle(hit->mBodyId.value());
            return hit;
        }

        // Test the visual mesh even when a shelf's simplified collision shape misses the ray.
        struct Candidates final : btBroadphaseAabbCallback
        {
            Impl& mScene;
            const BodyFilter& mFilter;
            btCollisionWorld::ClosestRayResultCallback mRay;

            Candidates(Impl& scene, const BodyFilter& filter, const btVector3& a, const btVector3& b)
                : mScene(scene), mFilter(filter), mRay(a, b)
            {
            }

            bool process(const btBroadphaseProxy* proxy) override
            {
                auto* object = static_cast<btCollisionObject*>(proxy->m_clientObject);
                const auto id = static_cast<std::uint32_t>(object->getUserIndex());
                if (!mFilter || mFilter(id))
                    btCollisionWorld::rayTestSingle(btTransform(btQuaternion::getIdentity(), mRay.m_rayFromWorld),
                        btTransform(btQuaternion::getIdentity(), mRay.m_rayToWorld), object,
                        mScene.interactionShape(mScene.mBodies.at(id)), object->getWorldTransform(), mRay);
                return true;
            }
        } candidates(*mImpl, filter, start, end);

        auto low = start;
        auto high = start;
        low.setMin(end);
        high.setMax(end);
        mImpl->mWorld.getBroadphase()->aabbTest(low, high, candidates);
        const auto& ray = candidates.mRay;
        if (!ray.hasHit())
            return {};
        const auto id = static_cast<std::uint32_t>(ray.m_collisionObject->getUserIndex());
        return Hit{ fromBullet(ray.m_hitPointWorld), fromBullet(ray.m_hitNormalWorld),
            static_cast<float>(ray.m_closestHitFraction), id, handle(id) };
    }

    bool Scene::hasInteractionLineOfSight(Point from, Point to, std::uint32_t target, const BodyFilter& filter) const
    {
        const auto* hit = mImpl->interactionHit(toBullet(from), toBullet(to), target, filter);
        return !hit || static_cast<std::uint32_t>(hit->getUserIndex()) == target;
    }

    bool Scene::hasLineOfSight(Point from, Point to, std::uint32_t target, const BodyFilter& filter) const
    {
        if (mImpl->mQueries)
        {
            Query query{ from, to };
            query.mFilter = &filter;
            const auto hit = mImpl->mQueries->cast(query);
            return !hit || hit->mBodyId == target;
        }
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

        if (mImpl->mQueries)
            return mImpl->mQueries->overlaps(it->second.mQueryBody, transform, actor);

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
        if (mImpl->mQueries)
        {
            auto& body = it->second;
            body.mPose = transform;
            if (body.mQueryBody)
                mImpl->mQueries->setTransform(body.mQueryBody, transform);
            if (body.mVisualBody)
                mImpl->mVisual->setTransform(body.mVisualBody, transform);
        }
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
        if (mImpl->mQueries)
        {
            auto& body = it->second;
            mImpl->mQueries->setEnabled(body.mQueryBody, enabled);
            if (body.mVisualBody)
                mImpl->mVisual->setEnabled(body.mVisualBody, enabled);
        }

        if (enabled)
            mImpl->mWorld.addCollisionObject(&object);
        else
            mImpl->mWorld.removeCollisionObject(&object);
        mImpl->mNavigation.clear();
    }

    void Scene::remove(std::uint32_t id)
    {
        setEnabled(id, false);
        if (auto it = mImpl->mBodies.find(id); mImpl->mQueries && it != mImpl->mBodies.end())
        {
            mImpl->mQueries->remove(it->second.mQueryBody);
            if (it->second.mVisualBody)
                mImpl->mVisual->remove(it->second.mVisualBody);
        }
        mImpl->mBodies.erase(id);
    }
}
