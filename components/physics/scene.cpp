#include "scene.hpp"
#include "backend/jolt/runtime.hpp"
#include "navigation.hpp"
#include "worldqueries.hpp"
#include <components/detournavigator/recastmeshbuilder.hpp>
#include <components/misc/bounds.hpp>
#include <components/navigation/navigator.hpp>
#include <components/navigation/pathnetwork.hpp>
#include <set>

#include <components/misc/convert.hpp>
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
        Misc::Vec3d vector(Point point)
        {
            return { point.mX, point.mY, point.mZ };
        }

        Point point(const Misc::Vec3d& v)
        {
            return { static_cast<float>(v.x()), static_cast<float>(v.y()), static_cast<float>(v.z()) };
        }

        void validateCenter(Point p)
        {
            if (!(vector(p).length2() <= 1e16f))
                throw std::invalid_argument("Invalid query center");
        }

        glm::dquat rotation(const Transform& pose)
        {
            const auto& r = pose.mRotation;
            const glm::dquat q(r[3], r[0], r[1], r[2]);
            validateCenter(pose.mPosition);
            if (!(std::abs(glm::dot(q, q) - 1) < 0.001))
                throw std::invalid_argument("Invalid collision transform");
            return q;
        }

        NavigationShape navigationShape(std::shared_ptr<const Resource::CollisionShape> source, float scale)
        {
            NavigationShape result;
            result.mIdentity = source.get();
            result.mSource = source;
            if (source->mRoot && std::holds_alternative<Resource::Heightfield>(*source->mRoot))
                result.mTerrain = std::make_shared<const TriangleMesh>(
                    std::get<Resource::Heightfield>(*source->mRoot).triangulate());
            result.mParts = [source, scale] {
                NavigationShape::Parts parts{ { glm::dmat4(1.0), Misc::Vec3d(scale, scale, scale) } };
                for (const auto& child : source->mChildren)
                {
                    glm::dmat4 pose(child.mTransform);
                    pose[3] = glm::dvec4(glm::dvec3(pose[3]) * double(scale), 1.0);
                    parts.push_back({ pose, Misc::Vec3d(child.mScale) * scale });
                }
                return parts;
            };
            result.mTriangles = [source, scale](const glm::dmat4& pose, Misc::Vec2f, Misc::Vec2f,
                                    const NavigationShape::Emit& emit) {
                const auto* box = source->mRoot ? std::get_if<Box>(&*source->mRoot) : nullptr;
                if (!box)
                    throw std::invalid_argument("Unsupported navigation geometry");
                const auto e = vector(box->mHalfExtents) * scale;
                constexpr std::array<int, 36> indices{ 0, 2, 3, 3, 1, 0, 0, 4, 6, 6, 2, 0, 0, 1, 5, 5, 4, 0,
                    7, 5, 1, 1, 3, 7, 7, 3, 2, 2, 6, 7, 7, 6, 4, 4, 5, 7 };
                for (std::size_t i = 0; i < indices.size(); i += 3)
                {
                    NavigationShape::Triangle triangle;
                    for (std::size_t j = 0; j < 3; ++j)
                    {
                        const int n = indices[i + j];
                        const glm::dvec4 corner(n & 1 ? -e.x() : e.x(), n & 2 ? -e.y() : e.y(),
                            n & 4 ? -e.z() : e.z(), 1.0);
                        triangle[j] = Misc::Convert::fromGlm(glm::vec3(pose * corner));
                    }
                    emit(triangle);
                }
            };
            return result;
        }

        // Freeze the broadphase bounds with the navigation pose while a door is in motion.
        void updateBounds(NavigationShape& navigation, const Bounds& bounds)
        {
            const Misc::Boundsd box(vector(bounds.mMin), vector(bounds.mMax));
            navigation.mBounds = [box](const glm::dmat4&) { return box; };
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
    }

    Transform interpolate(const Transform& from, const Transform& to, float progress)
    {
        if (progress <= 0)
            return from;
        if (progress >= 1)
            return to;

        const auto a = vector(from.mPosition);
        const auto b = vector(to.mPosition);
        const auto q = glm::slerp(rotation(from), rotation(to), double(progress));
        return { point(a + (b - a) * progress),
            { static_cast<float>(q.x), static_cast<float>(q.y), static_cast<float>(q.z),
                static_cast<float>(q.w) } };
    }

    struct Scene::Impl
    {
        struct Instance
        {
            bool mEnabled = true;
            bool mRagdoll = false;
            BodyHandle mHandle;
            BodyHandle mQueryBody;
            std::vector<BodyHandle> mParts;
            std::vector<BodyHandle> mMoving;
            PartTrack mTrack;
            PartTrack mReturnTrack;
            BodyHandle mVisualBody;
            // The content cache is weak. Keep the neutral mesh alive for the placement's lifetime.
            std::shared_ptr<const Resource::CollisionShape> mVisualSource;
            Transform mPose;
            float mScale = 1;
            NavigationShape mNavigation;
            Layer mLayer = Layer::World;
            std::optional<Transform> mNavigationPose;
        };

        std::map<std::uint32_t, Instance> mBodies;
        RigidPoses mPoses;
        std::optional<DynamicsSettings> mSimulation;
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
            const auto& source = instance.mNavigation.mSource;
            instance.mVisualSource = mLoadMesh(*source);
            const auto& mesh = instance.mVisualSource;
            const auto& geometry = mesh && mesh->hasCollision() ? mesh : source;
            instance.mVisualBody = visual().add(id, *geometry, instance.mPose, instance.mScale, instance.mLayer);
        }

        std::optional<std::uint32_t> interactionHit(
            Point start, Point end, std::uint32_t target, const BodyFilter& filter)
        {
            std::vector<std::uint32_t> clear;
            const BodyFilter remaining = [&](std::uint32_t id) {
                return (!filter || filter(id)) && std::ranges::find(clear, id) == clear.end();
            };
            for (;;)
            {
                Query query{ start, end };
                query.mFilter = &remaining;
                auto hit = mQueries->cast(query);
                if (!hit)
                    return {};
                const auto id = hit->mBodyId.value();
                const BodyFilter only = [id](std::uint32_t other) { return other == id; };
                query.mFilter = &only;
                if (id == target || !mLoadMesh || !mBodies.at(id).mParts.empty())
                    return id;
                prepareVisual(id);
                if (visual().cast(query))
                    return id;
                clear.push_back(id);
            }
        }

        std::map<std::pair<float, float>, std::shared_ptr<const Navigation::Navigator>> mNavigation;
        std::shared_ptr<const Navigation::PathNetwork> mGrid;
        std::shared_ptr<const Navigation::PathNetwork> mPathNetwork;
        std::set<std::uint32_t> mDisabledLinks;
        std::vector<std::shared_ptr<const Navigation::PathNetwork>> mNeighbours;

        std::shared_ptr<DetourNavigator::RecastMesh> buildMesh(const DetourNavigator::TileBounds& bounds) const
        {
            DetourNavigator::RecastMeshBuilder builder(bounds);
            for (const auto& [id, instance] : mBodies)
            {
                if (!instance.mEnabled || !instance.mParts.empty())
                    continue;
                const auto& current = instance.mNavigationPose ? *instance.mNavigationPose : instance.mPose;
                glm::dmat4 pose(rotation(current));
                pose[3] = glm::dvec4(Misc::Convert::toGlmDouble(vector(current.mPosition)), 1.0);
                if (getIntersection(bounds, DetourNavigator::makeObjectTileBounds(instance.mNavigation, pose)))
                    builder.addGeometry(instance.mNavigation, pose, DetourNavigator::AreaType_ground, {});
            }
            return std::move(builder).create({});
        }
    };

    Scene::Scene(const Geometry& geometry, std::shared_ptr<const Navigation::PathNetwork> grid,
        std::vector<std::shared_ptr<const Navigation::PathNetwork>> neighbours, InteractionMeshLoader loadMesh,
        std::optional<DynamicsSettings> dynamics, bool simulate)
        : mImpl(std::make_shared<Impl>())
    {
        if (!mImpl->mQueries)
            throw std::logic_error("World queries must be initialized before creating a physics scene");
        if (geometry.size() > std::numeric_limits<std::uint32_t>::max())
            throw std::length_error("Too many collision bodies");
        mImpl->mPlacements.reserve(geometry.size());
        if (simulate)
            mImpl->mSimulation = dynamics;
        mImpl->mLoadMesh = std::move(loadMesh);
        mImpl->mPathNetwork = std::move(grid);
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
            rotation(body.mTransform);
            instance.mNavigation = navigationShape(body.mShape, body.mScale);
            instance.mPose = body.mTransform;
            instance.mScale = body.mScale;
            const auto& shape = *body.mShape;
            const auto eligible = [&] {
                if (!dynamics || body.mLayer != Layer::World || shape.mUnsupportedJoint || shape.mParts.empty()
                    || shape.mParts.size() > 256)
                    return false;
                bool moving = false;
                for (const auto& part : shape.mParts)
                {
                    if (!part.mMovable)
                        continue;
                    if (!dynamics->mLayers[part.mLayer] || !(part.mMass > 0 && std::isfinite(part.mMass)))
                        return false;
                    moving = true;
                }
                return moving && std::ranges::none_of(shape.mChildren, [](const auto& child) {
                    return std::holds_alternative<std::shared_ptr<const TriangleMesh>>(child.mShape);
                });
            };
            if (body.mTrack)
            {
                instance.mTrack = body.mTrack;
                instance.mReturnTrack = body.mReturnTrack;
                instance.mParts
                    = mImpl->mQueries->addAssembly(body.mId, shape, body.mTransform, body.mScale, false, false);
                if (instance.mParts.empty() || instance.mParts.size() != instance.mTrack(0).size())
                    throw std::invalid_argument("Invalid kinematic topology");
                instance.mQueryBody = instance.mParts.front();
            }
            else if (eligible())
            {
                instance.mParts = mImpl->mQueries->addAssembly(
                    body.mId, shape, body.mTransform, body.mScale, dynamics->mSettle && !body.mNoSettle, simulate);
                instance.mQueryBody = instance.mParts.front();
                auto& poses = mImpl->mPoses[body.mId];
                for (std::size_t i = 0; i < shape.mParts.size(); ++i)
                {
                    if (!shape.mParts[i].mMovable)
                        continue;
                    instance.mMoving.push_back(instance.mParts[i]);
                    poses.push_back({ shape.mParts[i].mNode, body.mTransform });
                }
                if (instance.mParts.size() == 1)
                    instance.mLayer = Layer::Dynamic;
            }
            else
                instance.mQueryBody = mImpl->mQueries->add(body.mId, shape, body.mTransform, body.mScale, body.mLayer);
            updateBounds(instance.mNavigation, mImpl->mQueries->bounds(instance.mQueryBody));
        }
    }

    Scene::~Scene() = default;

    const Scene::RigidPoses& Scene::rigidPoses() const
    {
        return mImpl->mPoses;
    }

    bool Scene::addRagdoll(const Body& body, std::span<const RigidState> saved)
    {
        if (!mImpl->mSimulation || !body.mShape || mImpl->mBodies.contains(body.mId)
            || !(body.mScale > 0 && body.mScale <= 100))
            return false;
        const auto& source = *body.mShape;
        if (source.mUnsupportedJoint || source.mParts.size() < 2 || source.mParts.size() > 256
            || source.mJoints.size() + 1 != source.mParts.size())
            return false;
        auto shape = source;
        for (auto& part : shape.mParts)
        {
            if (!mImpl->mSimulation->mLayers[part.mLayer] || !(part.mMass > 0 && std::isfinite(part.mMass)))
                return false;
            part.mMovable = true;
        }
        auto parts = mImpl->mQueries->addAssembly(body.mId, shape, body.mTransform, body.mScale, true, true);
        auto& instance = mImpl->mBodies[body.mId];
        instance.mRagdoll = true;
        instance.mLayer = Layer::Dynamic;
        instance.mHandle = { static_cast<std::uint32_t>(mImpl->mPlacements.size()), mImpl->mGeneration };
        mImpl->mPlacements.push_back(body.mId);
        instance.mQueryBody = parts.front();
        instance.mMoving = parts;
        instance.mParts = std::move(parts);
        auto& poses = mImpl->mPoses[body.mId];
        for (const auto& part : shape.mParts)
            poses.push_back({ part.mNode, body.mTransform });
        if (std::ranges::equal(saved, poses, {}, &RigidState::mNode, &RigidState::mNode))
            setRigidPoses(body.mId, saved);
        return true;
    }

    void Scene::removeRagdoll(std::uint32_t id)
    {
        const auto it = mImpl->mBodies.find(id);
        if (it == mImpl->mBodies.end() || !it->second.mRagdoll)
            return;
        for (const auto handle : it->second.mParts)
            mImpl->mQueries->remove(handle);
        mImpl->mBodies.erase(it);
        mImpl->mPoses.erase(id);
    }

    bool Scene::articulated(std::uint32_t id) const
    {
        return mImpl->mBodies.at(id).mParts.size() > 1;
    }

    bool Scene::hasTrack(std::uint32_t id) const
    {
        const auto it = mImpl->mBodies.find(id);
        return it != mImpl->mBodies.end() && it->second.mTrack;
    }

    std::vector<RigidState> Scene::setProgress(std::uint32_t id, float progress, bool closing, const PartTrack* sequence)
    {
        const auto& instance = mImpl->mBodies.at(id);
        auto poses = sequence ? (*sequence)(progress)
            : closing && instance.mReturnTrack ? instance.mReturnTrack(1.f - progress) : instance.mTrack(progress);
        if (poses.size() != instance.mParts.size())
            throw std::invalid_argument("Sequence does not match collision topology");
        for (std::size_t i = 0; i < poses.size(); ++i)
            mImpl->mQueries->setTransform(instance.mParts.at(i), poses[i].mPose);
        return poses;
    }

    bool Scene::overlapsAt(std::uint32_t id, float progress, const Occupant& actor, bool closing) const
    {
        const auto& instance = mImpl->mBodies.at(id);
        if (!instance.mEnabled)
            return false;
        const auto poses = closing && instance.mReturnTrack ? instance.mReturnTrack(1.f - progress) : instance.mTrack(progress);
        for (std::size_t i = 0; i < poses.size(); ++i)
            if (mImpl->mQueries->overlaps(instance.mParts.at(i), poses[i].mPose, actor))
                return true;
        return false;
    }

    bool Scene::releaseParts(std::uint32_t id, std::span<const RigidState> poses)
    {
        if (!hasTrack(id) || poses.empty() || poses.size() > 256)
            return false;
        auto& instance = mImpl->mBodies.at(id);
        const auto& source = *instance.mNavigation.mSource;
        if (source.mUnsupportedJoint || !source.mJoints.empty()
            || !std::ranges::equal(poses, source.mParts, {}, &RigidState::mNode, &Resource::RigidPart::mNode))
            return false;
        if (mImpl->mSimulation)
        {
            auto shape = source;
            for (auto& part : shape.mParts)
            {
                if (!mImpl->mSimulation->mLayers[part.mLayer] || !(part.mMass > 0 && std::isfinite(part.mMass)))
                    return false;
                part.mMovable = true;
            }
            if (std::ranges::any_of(shape.mChildren, [](const auto& child) {
                    return std::holds_alternative<std::shared_ptr<const TriangleMesh>>(child.mShape);
                }))
                return false;
            auto parts = mImpl->mQueries->addAssembly(id, shape, instance.mPose, instance.mScale, false, true);
            for (const auto handle : instance.mParts)
                mImpl->mQueries->remove(handle);
            instance.mParts = std::move(parts);
            instance.mQueryBody = instance.mParts.front();
        }
        instance.mMoving = instance.mParts;
        instance.mTrack = {};
        instance.mReturnTrack = {};
        auto& current = mImpl->mPoses[id];
        current.assign(poses.begin(), poses.end());
        for (size_t i = 0; i < poses.size(); ++i)
        {
            if (mImpl->mSimulation)
                mImpl->mQueries->writeBody(instance.mMoving[i], poses[i]);
            else
                mImpl->mQueries->setTransform(instance.mMoving[i], poses[i].mPose);
            if (!instance.mEnabled)
                mImpl->mQueries->setEnabled(instance.mMoving[i], false);
        }
        return true;
    }

    void Scene::setRigidPoses(std::uint32_t id, std::span<const RigidState> poses)
    {
        auto& current = mImpl->mPoses.at(id);
        if (poses.size() != current.size()
            || !std::ranges::equal(poses, current, {}, &RigidState::mNode, &RigidState::mNode))
            throw std::invalid_argument("Rigid body topology changed");
        auto& instance = mImpl->mBodies.at(id);
        for (std::size_t i = 0; i < poses.size(); ++i)
        {
            if (mImpl->mSimulation)
                mImpl->mQueries->writeBody(instance.mMoving[i], poses[i]);
            else if (current[i].mPose != poses[i].mPose)
                mImpl->mQueries->setTransform(instance.mMoving[i], poses[i].mPose);
            current[i] = poses[i];
        }
    }

    void Scene::simulate(float seconds, std::span<const Pusher> actors)
    {
        if (!mImpl->mSimulation || mImpl->mPoses.empty())
            return;
        mImpl->mQueries->simulate(seconds, *mImpl->mSimulation, actors);
        for (auto& [id, poses] : mImpl->mPoses)
        {
            const auto& instance = mImpl->mBodies.at(id);
            if (!instance.mEnabled)
                continue;
            for (std::size_t i = 0; i < poses.size(); ++i)
            {
                auto state = mImpl->mQueries->readBody(instance.mMoving[i]);
                state.mNode = poses[i].mNode;
                poses[i] = state;
            }
        }
    }

    const WorldQueries& Scene::debugQueries() const
    {
        return *mImpl->mQueries;
    }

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
        const float radius = actor.mBounds.mRadius;
        const float height = actor.mBounds.mHeight;
        if (!(radius > 0 && height > 0))
            return {};
        const auto from = vector(query.mFrom);
        const auto to = vector(query.mTo);
        const Misc::Vec3d center = vector(actor.mFeet) + Misc::Vec3d(0, 0, height * 0.5f);
        const float halfSegment = std::max(0.f, query.mHeight * 0.5f - query.mRadius);
        const Misc::Vec3d extent(
            radius + query.mRadius, radius + query.mRadius, height * 0.5f + halfSegment + query.mRadius);
        for (int i = 0; i < 3; ++i)
            if (std::min(from[i], to[i]) > center[i] + extent[i] || std::max(from[i], to[i]) < center[i] - extent[i])
                return {};

        // Resolve initial overlap analytically before tracing against the upright cylinder.
        const auto delta = from - center;
        const Misc::Vec3d horizontal(delta.x(), delta.y(), 0);
        const auto radial = horizontal.length();
        const auto vertical = std::abs(delta.z()) - height * 0.5f - halfSegment;
        const auto outside = std::max(radial - radius, double(0));
        const auto above = std::max(vertical, double(0));
        if (outside * outside + above * above <= query.mRadius * query.mRadius)
        {
            const auto side = radial > 0 ? horizontal / radial : Misc::Vec3d(1, 0, 0);
            const Misc::Vec3d cap(0, 0, delta.z() < 0 ? -1 : 1);
            auto normal = outside > 0 || above > 0 ? side * outside + cap * above
                : vertical > radial - radius ? cap : side;
            normal.normalize();
            const auto surface = center + side * std::min(radial, double(radius))
                + cap * std::clamp(std::abs(delta.z()) - halfSegment, double(0), double(height * 0.5f));
            return Hit{ point(surface), point(normal), 0 };
        }
        if (from == to)
            return {};
        return Jolt::traceActor(query, actor);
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
        validateCenter(from);
        validateCenter(to);
        const auto accepts = select(filter);
        auto result = mImpl->mQueries->cast(hullQuery(from, to, shape, accepts), std::get_if<Box>(&shape));
        if (result)
            result->mBody = handle(result->mBodyId.value());
        return result;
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
        const auto bounds = Jolt::shapeBounds(*shape);
        const auto low = vector(bounds.mMin);
        const auto high = vector(bounds.mMax);
        return { point((low + high) * 0.5), point((high - low) * 0.5), bounds.mMin };
    }

    std::optional<Bounds> Scene::getBounds(BodyHandle body) const
    {
        const auto id = placement(body);
        if (!id)
            return {};
        const auto& instance = mImpl->mBodies.at(*id);
        auto result = mImpl->mQueries->bounds(instance.mQueryBody);
        for (auto handle : instance.mParts)
        {
            const auto b = mImpl->mQueries->bounds(handle);
            result.mMin = { std::min(result.mMin.mX, b.mMin.mX), std::min(result.mMin.mY, b.mMin.mY),
                std::min(result.mMin.mZ, b.mMin.mZ) };
            result.mMax = { std::max(result.mMax.mX, b.mMax.mX), std::max(result.mMax.mY, b.mMax.mY),
                std::max(result.mMax.mZ, b.mMax.mZ) };
        }
        return result;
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
        validateCenter(center);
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

    std::optional<Hit> Scene::cast(const Query& query) const
    {
        if (query.mVisual)
            return castInteraction(query.mFrom, query.mTo, query.mFilter ? *query.mFilter : BodyFilter{});
        auto hit = mImpl->mQueries->cast(query);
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
        if (!body->second.mEnabled || !(distance > 0))
            return false;

        // Trace to the same part of the door as the crosshair. A sphere contact may instead
        // select a point under the frame or behind a railing. The first hit must be this body.
        if (hit)
        {
            const auto start = vector(eyes);
            const auto offset = vector(*hit) - start;
            const auto length = offset.length();
            if (length > 0.001f && length <= distance + margin)
            {
                const auto end = start + offset * (std::min<double>(distance + margin, length + margin) / length);
                if (mImpl->interactionHit(eyes, point(end), target, filter) == target)
                    return true;
            }
        }

        const BodyFilter only = [target](std::uint32_t id) { return target == id; };
        for (const auto& contact : mImpl->mQueries->contacts(eyes, Sphere{ distance }, only))
            if (hasInteractionLineOfSight(eyes, contact.mPosition, target, filter))
                return true;
        return false;
    }

    std::optional<Hit> Scene::castInteraction(Point from, Point to, const BodyFilter& filter) const
    {
        if (from == to)
            return {};
        Query query{ from, to };
        auto ids = mImpl->mQueries->candidates(from, to);
        if (filter)
            std::erase_if(ids, [&](std::uint32_t id) { return !filter(id); });
        // The moving parts already have exact current hulls. Never cache a second
        // visual proxy at their bind pose.
        std::optional<Hit> moving;
        if (mImpl->mLoadMesh && !ids.empty())
        {
            const BodyFilter dynamic
                = [&](std::uint32_t id) { return !mImpl->mBodies.at(id).mParts.empty() && (!filter || filter(id)); };
            query.mFilter = &dynamic;
            moving = mImpl->mQueries->cast(query);
            std::erase_if(ids, dynamic);
        }
        for (const auto id : ids)
            mImpl->prepareVisual(id);
        std::ranges::sort(ids);
        const BodyFilter accepted = [&](std::uint32_t id) { return std::ranges::binary_search(ids, id); };
        query.mFilter = &accepted;
        auto hit = mImpl->visual().cast(query);
        if (moving && (!hit || moving->mFraction < hit->mFraction))
            hit = moving;
        if (hit)
            hit->mBody = handle(hit->mBodyId.value());
        return hit;
    }

    bool Scene::hasInteractionLineOfSight(Point from, Point to, std::uint32_t target, const BodyFilter& filter) const
    {
        const auto hit = mImpl->interactionHit(from, to, target, filter);
        return !hit || *hit == target;
    }

    bool Scene::hasLineOfSight(Point from, Point to, std::uint32_t target, const BodyFilter& filter) const
    {
        Query query{ from, to };
        query.mFilter = &filter;
        const auto hit = mImpl->mQueries->cast(query);
        return !hit || hit->mBodyId == target;
    }

    bool Scene::hasLinkedPathPoints(std::uint32_t owner) const
    {
        return mImpl->mPathNetwork && mImpl->mPathNetwork->mLinks.contains(owner);
    }

    bool Scene::setLinkedPathPointsEnabled(std::uint32_t owner, bool enabled)
    {
        if (!hasLinkedPathPoints(owner))
            return false;
        if (enabled ? mImpl->mDisabledLinks.erase(owner) != 0 : mImpl->mDisabledLinks.insert(owner).second)
        {
            mImpl->mGrid.reset();
            mImpl->mNavigation.clear();
        }
        return true;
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
            if (!mImpl->mGrid && mImpl->mPathNetwork)
                mImpl->mGrid = mImpl->mDisabledLinks.empty() ? mImpl->mPathNetwork
                    : mImpl->mPathNetwork->routingGrid(mImpl->mDisabledLinks);
            navigator = std::make_shared<Navigation::Navigator>(provider, mImpl->mGrid, mImpl->mNeighbours, shape);
        }
        return navigator;
    }

    bool Scene::overlaps(std::uint32_t id, const Transform& transform, const Occupant& actor) const
    {
        const auto it = mImpl->mBodies.find(id);
        return it != mImpl->mBodies.end() && it->second.mEnabled
            && mImpl->mQueries->overlaps(it->second.mQueryBody, transform, actor);
    }

    void Scene::setTransform(std::uint32_t id, const Transform& transform, bool settled)
    {
        const auto it = mImpl->mBodies.find(id);
        if (it == mImpl->mBodies.end())
            return;
        rotation(transform);
        auto& body = it->second;
        if (!body.mParts.empty())
            throw std::logic_error("Use rigid poses for a simulated placement");
        mImpl->mQueries->setTransform(body.mQueryBody, transform);
        if (body.mVisualBody)
            mImpl->mVisual->setTransform(body.mVisualBody, transform);
        if (settled)
        {
            body.mNavigationPose.reset();
            updateBounds(body.mNavigation, mImpl->mQueries->bounds(body.mQueryBody));
            if (body.mEnabled)
                mImpl->mNavigation.clear();
        }
        else if (!body.mNavigationPose)
            body.mNavigationPose = body.mPose;
        body.mPose = transform;
    }

    void Scene::setEnabled(std::uint32_t id, bool enabled)
    {
        const auto it = mImpl->mBodies.find(id);
        if (it == mImpl->mBodies.end())
            return;
        auto& body = it->second;
        if (body.mEnabled == enabled)
            return;
        if (body.mParts.empty())
            mImpl->mQueries->setEnabled(body.mQueryBody, enabled);
        for (auto part : body.mParts)
            mImpl->mQueries->setEnabled(part, enabled);
        if (body.mVisualBody)
            mImpl->mVisual->setEnabled(body.mVisualBody, enabled);
        body.mEnabled = enabled;
        mImpl->mNavigation.clear();
    }

    void Scene::remove(std::uint32_t id)
    {
        setEnabled(id, false);
        if (auto it = mImpl->mBodies.find(id); it != mImpl->mBodies.end())
        {
            if (it->second.mParts.empty())
                mImpl->mQueries->remove(it->second.mQueryBody);
            for (auto part : it->second.mParts)
                mImpl->mQueries->remove(part);
            mImpl->mPoses.erase(id);
            if (it->second.mVisualBody)
                mImpl->mVisual->remove(it->second.mVisualBody);
        }
        mImpl->mBodies.erase(id);
    }
}
