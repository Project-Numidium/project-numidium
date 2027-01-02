#include "scene.hpp"


#include "shape.hpp"
#include "runtime.hpp"

#include <Jolt/Physics/Collision/TransformedShape.h>

#include <Jolt/Core/Factory.h>
#include <Jolt/Core/JobSystemSingleThreaded.h>
#include <Jolt/Core/TempAllocator.h>
#include <Jolt/Physics/Body/BodyCreationSettings.h>
#include <Jolt/Physics/Collision/CastResult.h>
#include <Jolt/Physics/Collision/CollisionCollectorImpl.h>
#include <Jolt/Physics/Collision/GroupFilterTable.h>
#include <Jolt/Physics/Collision/RayCast.h>
#include <Jolt/Physics/Collision/Shape/BoxShape.h>
#include <Jolt/Physics/Collision/ShapeCast.h>
#include <Jolt/Physics/Constraints/SwingTwistConstraint.h>
#include <Jolt/Physics/PhysicsSystem.h>
#include <Jolt/RegisterTypes.h>
#include <map>

#include <algorithm>
#include <cmath>
#include <numbers>
#include <stdexcept>

namespace Physics::Jolt
{
    namespace
    {
        struct Runtime
        {
            Runtime()
            {
                if (JPH::Factory::sInstance)
                    throw std::logic_error("Jolt already initialized outside the physics provider");
                JPH::RegisterDefaultAllocator();
                JPH::Factory::sInstance = new JPH::Factory();
                JPH::RegisterTypes();
            }

            ~Runtime()
            {
                JPH::UnregisterTypes();
                delete JPH::Factory::sInstance;
                JPH::Factory::sInstance = nullptr;
            }
        };

        constexpr JPH::ObjectLayer fixedLayer = 0;
        constexpr JPH::ObjectLayer movingLayer = 1;
        constexpr JPH::ObjectLayer pusherLayer = 2;

        struct SceneLayers final : JPH::BroadPhaseLayerInterface,
                                   JPH::ObjectVsBroadPhaseLayerFilter,
                                   JPH::ObjectLayerPairFilter
        {
            JPH::uint GetNumBroadPhaseLayers() const override { return 1; }
            JPH::BroadPhaseLayer GetBroadPhaseLayer(JPH::ObjectLayer) const override { return JPH::BroadPhaseLayer(0); }
#if defined(JPH_EXTERNAL_PROFILE) || defined(JPH_PROFILE_ENABLED)
            const char* GetBroadPhaseLayerName(JPH::BroadPhaseLayer) const override
            {
                return "Scene";
            }
#endif
            bool ShouldCollide(JPH::ObjectLayer, JPH::BroadPhaseLayer) const override { return true; }
            bool ShouldCollide(JPH::ObjectLayer a, JPH::ObjectLayer b) const override
            {
                return a == movingLayer || b == movingLayer;
            }
        };

        JPH::RVec3 position(Point p)
        {
            const JPH::RVec3 v(p.mX, p.mY, p.mZ);
            if (!(v.LengthSq() <= 1e16))
                throw std::invalid_argument("Invalid physics coordinates");
            return v;
        }

        template <class V>
        Point point(const V& v)
        {
            return { static_cast<float>(v.GetX()), static_cast<float>(v.GetY()), static_cast<float>(v.GetZ()) };
        }
    }

    struct Scene::Impl
    {
        struct Entry
        {
            JPH::BodyID mId;
            std::uint32_t mPlacement;
            Layer mLayer;
            std::uint64_t mGeneration;
            Usage mUsage;
            bool mResume = false;
        };

        std::vector<std::uint32_t> mFree;
        SceneLayers mLayers;
        std::unique_ptr<JPH::JobSystemSingleThreaded> mJobs;
        std::map<std::uint32_t, std::vector<JPH::Ref<JPH::TwoBodyConstraint>>> mJoints;
        JPH::PhysicsSystem mSystem;
        std::vector<Entry> mBodies;

        Impl()
        {
            mSystem.Init(Scene::sCapacity, 0, 1024, 1024, mLayers, mLayers, mLayers);
        }

        ~Impl()
        {
            auto& bodies = mSystem.GetBodyInterface();
            for (const auto& [id, joints] : mJoints)
                for (const auto& joint : joints)
                    mSystem.RemoveConstraint(joint);
            for (const auto& body : mBodies)
            {
                if (body.mId.IsInvalid())
                    continue;
                if (bodies.IsAdded(body.mId))
                    bodies.RemoveBody(body.mId);
                bodies.DestroyBody(body.mId);
            }
        }

        const Entry& get(BodyHandle handle) const
        {
            if (handle.mIndex >= mBodies.size())
                throw std::invalid_argument("Invalid physics handle");
            const auto& entry = mBodies[handle.mIndex];
            if (entry.mId.IsInvalid() || handle.mGeneration != entry.mGeneration)
                throw std::invalid_argument("Stale physics handle");
            return entry;
        }

        struct Filter final : JPH::BodyFilter
        {
            const Impl& mScene;
            const Query& mQuery;
            const QueryFilter& mFilter;
            const bool mHull;
            mutable std::optional<Hit> mFace;

            // A vertical hull wholly over a horizontal box face has an exact time of impact.
            // GJK can otherwise report initial penetration on very wide, shallow boxes.
            bool resolveBoxSweep(const JPH::Body& body, BodyHandle handle, std::uint32_t id) const
            {
                const auto from = mQuery.mFrom;
                const auto to = mQuery.mTo;
                if (!mQuery.mCylinder || mQuery.mOverlap || body.GetShape()->GetSubType() != JPH::EShapeSubType::Box
                    || body.GetRotation() != JPH::Quat::sIdentity())
                    return false;
                const auto p = body.GetPosition();
                const auto half = body.GetShape()->GetLocalBounds().mMax;
                // First contact at the end of the sweep is a miss.
                const auto outside = [](double a, double b, double center, double extent) {
                    return (a < center - extent && b <= center - extent)
                        || (a > center + extent && b >= center + extent);
                };
                if (outside(from.mX, to.mX, p.GetX(), half.GetX() + mQuery.mRadius)
                    || outside(from.mY, to.mY, p.GetY(), half.GetY() + mQuery.mRadius)
                    || outside(from.mZ, to.mZ, p.GetZ(), half.GetZ() + mQuery.mHeight / 2))
                    return true;
                if (from.mX != to.mX || from.mY != to.mY || from.mZ == to.mZ
                    || std::abs(from.mX - p.GetX()) + mQuery.mRadius > half.GetX()
                    || std::abs(from.mY - p.GetY()) + mQuery.mRadius > half.GetY())
                    return false;
                const float sign = from.mZ > to.mZ ? 1.f : -1.f;
                const double surface = p.GetZ() + sign * half.GetZ();
                const double distance = sign * (from.mZ - surface) - mQuery.mHeight * 0.5;
                if (distance < 0)
                    return false;
                const auto fraction = static_cast<float>(distance / std::abs(to.mZ - from.mZ));
                if (fraction < 1 && (!mFace || fraction < mFace->mFraction))
                    mFace = Hit{ { from.mX, from.mY, static_cast<float>(surface) }, { 0, 0, sign }, fraction, id, handle };
                return true;
            }

            Filter(const Impl& scene, const Query& query, const QueryFilter& filter, bool hull)
                : mScene(scene)
                , mQuery(query)
                , mFilter(filter)
                , mHull(hull)
            {
            }

            bool ShouldCollideLocked(const JPH::Body& body) const override
            {
                const auto index = static_cast<std::uint32_t>(body.GetUserData());
                const Entry& entry = mScene.mBodies.at(index);
                if (mQuery.mIgnoreDynamic && entry.mLayer == Layer::Dynamic)
                    return false;
                if ((entry.mUsage == Usage::Rays && mHull)
                    || (entry.mUsage == Usage::Hulls && !mHull))
                    return false;
                const BodyHandle handle{ index, entry.mGeneration };
                return mFilter.accepts(entry.mLayer, handle, entry.mPlacement)
                    && (!mQuery.mFilter || !*mQuery.mFilter || (*mQuery.mFilter)(entry.mPlacement))
                    && !resolveBoxSweep(body, handle, entry.mPlacement);
            }
        };
    };

    namespace
    {
        void ensureRuntime()
        {
            static Runtime runtime;
        }
    }

    Bounds shapeBounds(const Resource::CollisionShape& source)
    {
        ensureRuntime();
        const auto shape = buildShape(source);
        // GetLocalBounds is relative to the center of mass, not the authored origin.
        const auto bounds = shape->GetLocalBounds();
        const auto center = shape->GetCenterOfMass();
        return { point(center + bounds.mMin), point(center + bounds.mMax) };
    }

    std::optional<Hit> traceActor(const Query& query, const Occupant& actor)
    {
        ensureRuntime();
        const float radius = actor.mBounds.mRadius;
        const float height = actor.mBounds.mHeight;
        Resource::CollisionShape source;
        source.mRoot = Cylinder{ radius, height };
        const auto cylinder = buildShape(source);
        const auto center = position(actor.mFeet) + JPH::Vec3(0, 0, height / 2);
        const JPH::TransformedShape target(center, JPH::Quat::sIdentity(), cylinder, JPH::BodyID());
        const auto start = position(query.mFrom);
        const JPH::Vec3 delta(position(query.mTo) - start);
        if (query.mRadius == 0)
        {
            const JPH::RRayCast ray(start, delta);
            JPH::RayCastResult result;
            if (!target.CastRay(ray, result))
                return {};
            const auto p = ray.GetPointOnRay(result.mFraction);
            return Hit{ point(p), point(target.GetWorldSpaceSurfaceNormal(result.mSubShapeID2, p)), result.mFraction };
        }

        // Actor targeting uses a swept sphere or capsule, even for movement cylinder requests.
        Query probe = query;
        probe.mCylinder = false;
        const auto hull = queryHull(probe);
        auto transform = JPH::RMat44::sTranslation(start);
        transform.SetAxisY(JPH::Vec3::sAxisZ());
        transform.SetAxisZ(-JPH::Vec3::sAxisY());
        const auto sweep = JPH::RShapeCast::sFromWorldTransform(hull, JPH::Vec3::sOne(), transform, delta);
        JPH::ShapeCastSettings settings;
        settings.mUseShrunkenShapeAndConvexRadius = true;
        JPH::ClosestHitCollisionCollector<JPH::CastShapeCollector> collector;
        target.CastShape(sweep, settings, start, collector);
        if (!collector.HadHit())
            return {};
        const auto& result = collector.mHit;
        return Hit{ point(start + result.mContactPointOn2), point(-result.mPenetrationAxis.Normalized()),
            result.mFraction };
    }

    Scene::Scene()
    {
        ensureRuntime();
        mImpl = std::make_unique<Impl>();
    }

    Scene::~Scene() = default;

    BodyHandle Scene::add(std::uint32_t placementId, const Resource::CollisionShape& source, const Transform& transform,
        Layer layer, float scale, Usage usage, const Resource::RigidPart* dynamic)
    {
        const auto& q = transform.mRotation;
        if (!(scale > 0 && scale <= 1e4f))
            throw std::invalid_argument("Invalid physics scale");
        auto shape = buildShape(source);
        if (scale != 1)
        {
            const auto scaled = shape->ScaleShape(JPH::Vec3::sReplicate(scale));
            if (scaled.HasError())
                throw std::invalid_argument(scaled.GetError().c_str());
            shape = scaled.Get();
        }
        const JPH::Quat rotation(q[0], q[1], q[2], q[3]);
        if (!rotation.IsNormalized())
            throw std::invalid_argument("Invalid physics rotation");
        JPH::BodyCreationSettings settings(shape, position(transform.mPosition), rotation,
            dynamic ? JPH::EMotionType::Dynamic : JPH::EMotionType::Static, dynamic ? movingLayer : fixedLayer);
        if (dynamic)
        {
            for (float value :
                { dynamic->mFriction, dynamic->mRestitution, dynamic->mLinearDamping, dynamic->mAngularDamping })
                if (!std::isfinite(value))
                    throw std::invalid_argument("Invalid rigid body response");
            settings.mOverrideMassProperties = JPH::EOverrideMassProperties::CalculateInertia;
            settings.mMassPropertiesOverride.mMass = dynamic->mMass;
            settings.mFriction = std::clamp(dynamic->mFriction, 0.f, 1.f);
            settings.mRestitution = std::clamp(dynamic->mRestitution, 0.f, 1.f);
            settings.mLinearDamping = std::clamp(dynamic->mLinearDamping, 0.f, 1.f);
            settings.mAngularDamping = std::clamp(dynamic->mAngularDamping, 0.f, 1.f);
            settings.mMotionQuality = JPH::EMotionQuality::LinearCast;
        }
        const bool append = mImpl->mFree.empty();
        const auto index = append ? static_cast<std::uint32_t>(mImpl->mBodies.size()) : mImpl->mFree.back();
        settings.mUserData = index;
        if (append)
            mImpl->mBodies.emplace_back();
        auto& entry = mImpl->mBodies[index];
        entry = { {}, placementId, layer, allocateBodyGeneration(), usage };
        entry.mId = mImpl->mSystem.GetBodyInterface().CreateAndAddBody(settings, JPH::EActivation::DontActivate);
        if (entry.mId.IsInvalid())
        {
            if (append)
                mImpl->mBodies.pop_back();
            throw std::runtime_error("Jolt scene capacity exceeded");
        }
        if (!append)
            mImpl->mFree.pop_back();
        return { index, entry.mGeneration };
    }

    std::vector<BodyHandle> Scene::addAssembly(std::uint32_t placementId, const Resource::CollisionShape& shape,
        const Transform& transform, float scale, bool settle, bool simulate)
    {
        auto& bodies = mImpl->mSystem.GetBodyInterface();
        std::vector<BodyHandle> handles;
        handles.reserve(shape.mParts.size());
        try
        {
            for (const auto& part : shape.mParts)
            {
                Resource::CollisionShape source;
                for (const auto& child : shape.mChildren)
                    if (child.mRecordIndex == static_cast<int>(part.mNode))
                        source.mChildren.push_back(child);
                const auto handle = add(placementId, source, transform, part.mMovable ? Layer::Dynamic : Layer::World,
                    scale, Usage::All, simulate && part.mMovable ? &part : nullptr);
                handles.push_back(handle);
                if (simulate && settle && part.mMovable)
                    bodies.ActivateBody(mImpl->get(handle).mId);
            }
            if (!simulate || shape.mJoints.empty())
                return handles;

            JPH::Ref<JPH::GroupFilterTable> filter = new JPH::GroupFilterTable(static_cast<unsigned>(handles.size()));
            for (unsigned i = 0; i < handles.size(); ++i)
                bodies.SetCollisionGroup(mImpl->get(handles[i]).mId, JPH::CollisionGroup(filter, placementId, i));

            const auto& q = transform.mRotation;
            const JPH::Quat rotation(q[0], q[1], q[2], q[3]);
            const auto frame
                = [&](const Resource::SwingJoint::End& end, JPH::RVec3& pivot, JPH::Vec3& twist, JPH::Vec3& plane) {
                      const auto it = std::ranges::find(shape.mParts, end.mBody, &Resource::RigidPart::mBody);
                      if (it == shape.mParts.end())
                          throw std::invalid_argument("Joint endpoint missing");
                      const auto axis = [&](const glm::vec3& v, float w) {
                          const auto local = it->mFrame * glm::vec4(v, w);
                          return rotation * JPH::Vec3(local.x, local.y, local.z);
                      };
                      pivot = position(transform.mPosition) + axis(end.mPivot, 1.f) * scale;
                      twist = axis(end.mTwist, 0.f).NormalizedOr(JPH::Vec3::sZero());
                      plane = axis(end.mPlane, 0.f);
                      plane = (plane - twist * plane.Dot(twist)).NormalizedOr(JPH::Vec3::sZero());
                      if (!(pivot.LengthSq() <= 1e16) || !twist.IsNormalized() || !plane.IsNormalized())
                          throw std::invalid_argument("Degenerate joint axes");
                      return static_cast<unsigned>(it - shape.mParts.begin());
                  };

            for (const auto& joint : shape.mJoints)
            {
                for (float value :
                    { joint.mCone, joint.mPlaneMin, joint.mPlaneMax, joint.mTwistMin, joint.mTwistMax, joint.mFriction })
                    if (!std::isfinite(value))
                        throw std::invalid_argument("Invalid joint limits");
                JPH::SwingTwistConstraintSettings settings;
                const auto a = frame(joint.mA, settings.mPosition1, settings.mTwistAxis1, settings.mPlaneAxis1);
                const auto b = frame(joint.mB, settings.mPosition2, settings.mTwistAxis2, settings.mPlaneAxis2);
                if (a == b || (!shape.mParts[a].mMovable && !shape.mParts[b].mMovable))
                    throw std::invalid_argument("Invalid joint endpoints");
                filter->DisableCollision(a, b);
                // Jolt uses a symmetric swing cone about the authored twist axis.
                constexpr float pi = std::numbers::pi_v<float>;
                settings.mNormalHalfConeAngle = std::clamp(joint.mCone, 0.f, pi);
                settings.mPlaneHalfConeAngle = std::min(pi, std::max(std::abs(joint.mPlaneMin), std::abs(joint.mPlaneMax)));
                settings.mTwistMinAngle = std::clamp(joint.mTwistMin, -pi, pi);
                settings.mTwistMaxAngle = std::clamp(joint.mTwistMax, settings.mTwistMinAngle, pi);
                settings.mMaxFrictionTorque = std::max(0.f, joint.mFriction) * scale * scale;
                JPH::Ref<JPH::TwoBodyConstraint> constraint
                    = bodies.CreateConstraint(&settings, mImpl->get(handles[a]).mId, mImpl->get(handles[b]).mId);
                mImpl->mSystem.AddConstraint(constraint);
                mImpl->mJoints[placementId].push_back(constraint);
            }
            return handles;
        }
        catch (...)
        {
            for (const auto handle : handles)
                remove(handle);
            throw;
        }
    }

    RigidState Scene::readBody(BodyHandle handle) const
    {
        const auto id = mImpl->get(handle).mId;
        auto& bodies = mImpl->mSystem.GetBodyInterface();
        JPH::RVec3 p;
        JPH::Quat q;
        bodies.GetPositionAndRotation(id, p, q);
        return { 0, { point(p), { q.GetX(), q.GetY(), q.GetZ(), q.GetW() } }, point(bodies.GetLinearVelocity(id)),
            point(bodies.GetAngularVelocity(id)), bodies.IsActive(id) };
    }

    void Scene::writeBody(BodyHandle handle, const RigidState& state)
    {
        const auto id = mImpl->get(handle).mId;
        auto& bodies = mImpl->mSystem.GetBodyInterface();
        setTransform(handle, state.mPose);
        bodies.SetLinearAndAngularVelocity(id, JPH::Vec3(position(state.mLinear)), JPH::Vec3(position(state.mAngular)));
        if (bodies.IsAdded(id))
        {
            if (state.mAwake)
                bodies.ActivateBody(id);
            else if (bodies.IsActive(id))
                bodies.DeactivateBody(id);
        }
    }

    void Scene::simulate(float seconds, const DynamicsSettings& settings, std::span<const Pusher> actors)
    {
        if (!(seconds > 0 && seconds <= 1))
            throw std::invalid_argument("Invalid rigid simulation step");
        auto& system = mImpl->mSystem;
        if (!mImpl->mJobs)
        {
            mImpl->mJobs = std::make_unique<JPH::JobSystemSingleThreaded>(JPH::cMaxPhysicsJobs);
            auto tuning = system.GetPhysicsSettings();
            tuning.mNumVelocitySteps = 20;
            tuning.mNumPositionSteps = 5;
            tuning.mPointVelocitySleepThreshold = 1.f;
            system.SetPhysicsSettings(tuning);
        }
        system.SetGravity(JPH::Vec3(0, 0, -settings.mGravity));
        auto& bodies = system.GetBodyInterface();
        // Temporary proxies only participate in the solver. No actor can leak into a scene ray or
        // collide with itself during movement prediction. Never sweep a teleport across the cell.
        struct Proxies
        {
            JPH::BodyInterface& mBodies;
            std::vector<JPH::BodyID> mIds;
            ~Proxies()
            {
                for (auto id : mIds)
                {
                    mBodies.RemoveBody(id);
                    mBodies.DestroyBody(id);
                }
            }
        } proxies{ bodies, {} };
        proxies.mIds.reserve(actors.size());
        for (const auto& actor : actors)
        {
            const auto& bounds = actor.mActor.mBounds;
            const float radius = bounds.mRadius * settings.mActorRadiusScale;
            if (!(radius > 0 && bounds.mHeight >= 2 * radius && settings.mMaxPushSpeed > 0))
                continue;
            Resource::CollisionShape source;
            source.mRoot = Cylinder{ radius, bounds.mHeight };
            const auto end = position(actor.mActor.mFeet) + JPH::Vec3(0, 0, bounds.mHeight / 2);
            const auto travel = JPH::Vec3(position(actor.mActor.mFeet) - position(actor.mPrevious));
            const auto delta = travel.NormalizedOr(JPH::Vec3::sZero());
            const float distance = std::min(travel.Length(), settings.mMaxPushSpeed * seconds);
            JPH::BodyCreationSettings proxy(buildShape(source), end - delta * distance, JPH::Quat::sIdentity(),
                JPH::EMotionType::Kinematic, pusherLayer);
            proxy.mLinearVelocity = delta * (distance / seconds);
            proxy.mFriction = 0;
            const auto id = bodies.CreateAndAddBody(proxy, JPH::EActivation::Activate);
            if (id.IsInvalid())
                throw std::runtime_error("No room for actor proxy");
            proxies.mIds.push_back(id);
        }
        JPH::TempAllocatorMalloc scratch;
        const auto result = system.Update(seconds, 2, &scratch, mImpl->mJobs.get());
        if (result != JPH::EPhysicsUpdateError::None)
            throw std::runtime_error("Jolt solver capacity exceeded");
    }

    void Scene::setEnabled(BodyHandle handle, bool enabled)
    {
        const auto id = mImpl->get(handle).mId;
        auto& bodies = mImpl->mSystem.GetBodyInterface();
        if (const auto it = mImpl->mJoints.find(mImpl->get(handle).mPlacement); it != mImpl->mJoints.end())
            for (auto& joint : it->second)
                joint->SetEnabled(enabled);
        if (bodies.IsAdded(id) == enabled)
            return;
        auto& entry = mImpl->mBodies[handle.mIndex];
        if (enabled)
            bodies.AddBody(id, entry.mResume ? JPH::EActivation::Activate : JPH::EActivation::DontActivate);
        else
        {
            entry.mResume = bodies.IsActive(id);
            bodies.RemoveBody(id);
        }
    }

    void Scene::remove(BodyHandle handle)
    {
        if (auto joints = mImpl->mJoints.extract(mImpl->get(handle).mPlacement))
            for (auto& joint : joints.mapped())
                mImpl->mSystem.RemoveConstraint(joint);
        const auto id = mImpl->get(handle).mId;
        auto& bodies = mImpl->mSystem.GetBodyInterface();
        if (bodies.IsAdded(id))
            bodies.RemoveBody(id);
        bodies.DestroyBody(id);
        mImpl->mBodies[handle.mIndex].mId = JPH::BodyID();
        mImpl->mFree.push_back(handle.mIndex);
    }

    void Scene::setTransform(BodyHandle handle, const Transform& transform)
    {
        const auto& q = transform.mRotation;
        const JPH::Quat rotation(q[0], q[1], q[2], q[3]);
        if (!rotation.IsNormalized())
            throw std::invalid_argument("Invalid physics rotation");
        mImpl->mSystem.GetBodyInterface().SetPositionAndRotation(
            mImpl->get(handle).mId, position(transform.mPosition), rotation, JPH::EActivation::DontActivate);
    }

    void Scene::move(BodyHandle handle, Point p)
    {
        mImpl->mSystem.GetBodyInterface().SetPosition(mImpl->get(handle).mId, position(p), JPH::EActivation::DontActivate);
    }

    std::uint32_t Scene::placement(BodyHandle handle) const
    {
        return mImpl->get(handle).mPlacement;
    }

    std::vector<std::uint32_t> Scene::candidates(Point from, Point to) const
    {
        const JPH::Vec3 a(position(from)), b(position(to));
        const JPH::AABox bounds(JPH::Vec3::sMin(a, b), JPH::Vec3::sMax(a, b));
        const auto& system = mImpl->mSystem;
        JPH::AllHitCollisionCollector<JPH::CollideShapeBodyCollector> collector;
        system.GetBroadPhaseQuery().CollideAABox(bounds, collector);
        std::vector<std::uint32_t> placements;
        placements.reserve(collector.mHits.size());
        for (const auto id : collector.mHits)
        {
            JPH::BodyLockRead lock(system.GetBodyLockInterface(), id);
            if (!lock.Succeeded())
                throw std::logic_error("Lost visual candidate");
            placements.push_back(mImpl->mBodies.at(lock.GetBody().GetUserData()).mPlacement);
        }
        return placements;
    }

    void Scene::debugTriangles(const WorldQueries::DrawTriangle& emit) const
    {
        constexpr int batch = 128;
        JPH::Float3 vertices[3 * batch];
        JPH::TransformedShape::GetTrianglesContext context;
        for (const auto& entry : mImpl->mBodies)
        {
            // Terrain has a distinct ray representation. Draw its physical surface once.
            if (entry.mId.IsInvalid() || entry.mUsage == Usage::Rays)
                continue;
            JPH::BodyLockRead lock(mImpl->mSystem.GetBodyLockInterface(), entry.mId);
            if (!lock.Succeeded() || !lock.GetBody().IsInBroadPhase())
                continue;
            const auto& body = lock.GetBody();
            const auto bounds = body.GetWorldSpaceBounds();
            JPH::AllHitCollisionCollector<JPH::TransformedShapeCollector> leaves;
            body.GetTransformedShape().CollectTransformedShapes(bounds, leaves);
            for (const auto& leaf : leaves.mHits)
            {
                const auto origin = leaf.mShapePositionCOM;
                leaf.GetTrianglesStart(context, bounds, origin);
                const auto vertex = [&](int index) {
                    return point(origin + JPH::Vec3(vertices[index]));
                };
                while (const int count = leaf.GetTrianglesNext(context, batch, vertices))
                    for (int i = 0; i < count * 3; i += 3)
                        emit(vertex(i), vertex(i + 1), vertex(i + 2));
            }
        }
    }

    Bounds Scene::bounds(BodyHandle handle) const
    {
        JPH::BodyLockRead lock(mImpl->mSystem.GetBodyLockInterface(), mImpl->get(handle).mId);
        if (!lock.Succeeded())
            throw std::logic_error("Lost world query body");
        const auto& bounds = lock.GetBody().GetWorldSpaceBounds();
        return { point(bounds.mMin), point(bounds.mMax) };
    }

    bool Scene::overlaps(BodyHandle handle, const Transform& pose, const Occupant& actor) const
    {
        const float r = actor.mBounds.mRadius;
        const float h = actor.mBounds.mHeight;
        const Point center{ actor.mFeet.mX, actor.mFeet.mY, actor.mFeet.mZ + h / 2 };
        const auto base = position(center);
        const auto hull = queryHull({ center, center, r, h, true, true });
        JPH::BodyLockRead lock(mImpl->mSystem.GetBodyLockInterface(), mImpl->get(handle).mId);
        if (!lock.Succeeded())
            throw std::logic_error("Lost world query body");
        auto candidate = lock.GetBody().GetTransformedShape();
        const auto& q = pose.mRotation;
        const JPH::Quat rotation(q[0], q[1], q[2], q[3]);
        if (!rotation.IsNormalized())
            throw std::invalid_argument("Invalid overlap rotation");
        candidate.SetWorldTransform(position(pose.mPosition), rotation, JPH::Vec3::sOne());
        auto transform = JPH::RMat44::sTranslation(base);
        transform.SetAxisY(JPH::Vec3::sAxisZ());
        transform.SetAxisZ(-JPH::Vec3::sAxisY());
        JPH::AnyHitCollisionCollector<JPH::CollideShapeCollector> collector;
        JPH::CollideShapeSettings settings;
        settings.mBackFaceMode = JPH::EBackFaceMode::CollideWithBackFaces;
        candidate.CollideShape(hull, JPH::Vec3::sOne(), transform, settings, base, collector);
        return collector.HadHit();
    }

    std::vector<Hit> Scene::sweepBody(
        BodyHandle handle, Point from, Point to, const BodyFilter& filter) const
    {
        if (from == to)
            return {};
        const auto& system = mImpl->mSystem;
        JPH::TransformedShape hull;
        {
            JPH::BodyLockRead lock(system.GetBodyLockInterface(), mImpl->get(handle).mId);
            if (!lock.Succeeded())
                throw std::logic_error("Lost body during sweep");
            hull = lock.GetBody().GetTransformedShape();
        }
        // Keep the registered hull's orientation and scale. The solver supplies the
        // center of each probe independently of the simulation pose.
        const auto start = position(from);
        const JPH::Vec3 motion(position(to) - start);
        const auto transform = JPH::RMat44::sRotationTranslation(hull.mShapeRotation, start);
        const auto sweep = JPH::RShapeCast::sFromWorldTransform(hull.mShape, hull.GetShapeScale(), transform, motion);
        const Query probe{ from, to, 0, 0, false, false, &filter };
        const QueryFilter others{ Layer::All, handle };
        const Impl::Filter accept(*mImpl, probe, others, true);
        JPH::ShapeCastSettings settings;
        settings.mBackFaceModeTriangles = JPH::EBackFaceMode::CollideWithBackFaces;
        settings.mUseShrunkenShapeAndConvexRadius = true;
        settings.mReturnDeepestPoint = false;
        // Overlap rejection and projectile notifications need candidates beyond the first hit.
        JPH::AllHitCollisionCollector<JPH::CastShapeCollector> collector;
        system.GetNarrowPhaseQuery().CastShape(sweep, settings, start, collector, {}, {}, accept);
        std::vector<Hit> results;
        results.reserve(collector.mHits.size());
        for (const auto& hit : collector.mHits)
        {
            if (hit.mFraction >= 1)
                continue;
            JPH::BodyLockRead lock(system.GetBodyLockInterface(), hit.mBodyID2);
            if (!lock.Succeeded())
                throw std::logic_error("Lost candidate during sweep");
            const auto index = static_cast<std::uint32_t>(lock.GetBody().GetUserData());
            const auto& entry = mImpl->mBodies.at(index);
            results.push_back({ point(start + hit.mContactPointOn2),
                point(-hit.mPenetrationAxis.NormalizedOr(JPH::Vec3::sZero())), hit.mFraction, entry.mPlacement,
                { index, entry.mGeneration } });
        }
        std::stable_sort(results.begin(), results.end(), [](const Hit& a, const Hit& b) {
            return a.mFraction < b.mFraction;
        });
        return results;
    }

    std::vector<BodyContact> Scene::bodyContacts(
        BodyHandle handle, const BodyFilter& filter, std::optional<Point> at) const
    {
        const auto& system = mImpl->mSystem;
        JPH::TransformedShape shape;
        {
            // Never nest a body read lock inside the broadphase query.
            JPH::BodyLockRead lock(system.GetBodyLockInterface(), mImpl->get(handle).mId);
            if (!lock.Succeeded())
                throw std::logic_error("Lost contact query body");
            shape = lock.GetBody().GetTransformedShape();
        }

        if (at)
            shape.SetWorldTransform(position(*at), shape.mShapeRotation, shape.GetShapeScale());
        const auto base = shape.mShapePositionCOM;
        const Query probe{ point(base), point(base), 0, 0, true, false, &filter };
        const QueryFilter others{ Layer::All, handle };
        const Impl::Filter accept(*mImpl, probe, others, true);
        JPH::CollideShapeSettings settings;
        settings.mBackFaceMode = JPH::EBackFaceMode::CollideWithBackFaces;
        JPH::AllHitCollisionCollector<JPH::CollideShapeCollector> collector;
        system.GetNarrowPhaseQuery().CollideShape(shape.mShape, shape.GetShapeScale(),
            shape.GetCenterOfMassTransform(), settings, base, collector, {}, {}, accept);
        std::vector<BodyContact> results;
        for (const auto& contact : collector.mHits)
        {
            if (contact.mPenetrationDepth < 0)
                continue;
            JPH::BodyLockRead lock(system.GetBodyLockInterface(), contact.mBodyID2);
            if (!lock.Succeeded())
                throw std::logic_error("Lost body during contact query");
            const auto index = static_cast<std::uint32_t>(lock.GetBody().GetUserData());
            JPH::SubShapeID remainder;
            const auto* leaf = shape.mShape->GetLeafShape(contact.mSubShapeID1, remainder);
            results.push_back({ mImpl->mBodies.at(index).mPlacement, point(base + contact.mContactPointOn1),
                point(base + contact.mContactPointOn2), point(contact.mPenetrationAxis.NormalizedOr(JPH::Vec3::sAxisZ())),
                leaf && leaf->GetSubType() == JPH::EShapeSubType::Mesh, contact.mPenetrationDepth });
        }
        return results;
    }

    std::vector<Contact> Scene::contacts(Point center, const QueryShape& shape, const BodyFilter& filter) const
    {
        const auto base = position(center);
        Resource::CollisionShape source;
        std::visit([&](const auto& value) { source.mRoot = value; }, shape);
        const auto hull = buildShape(source);
        const Query query{ center, center, 0, 0, true, false, &filter };
        const QueryFilter all;
        const Impl::Filter accept(*mImpl, query, all, true);
        JPH::CollideShapeSettings settings;
        settings.mBackFaceMode = JPH::EBackFaceMode::CollideWithBackFaces;
        JPH::AllHitCollisionCollector<JPH::CollideShapeCollector> collector;
        const auto& system = mImpl->mSystem;
        system.GetNarrowPhaseQuery().CollideShape(hull, JPH::Vec3::sOne(), JPH::RMat44::sTranslation(base),
            settings, base, collector, {}, {}, accept);
        std::vector<Contact> results;
        for (const auto& contact : collector.mHits)
        {
            if (contact.mPenetrationDepth < 0)
                continue;
            JPH::BodyLockRead lock(system.GetBodyLockInterface(), contact.mBodyID2);
            if (!lock.Succeeded())
                throw std::logic_error("Lost body during overlap");
            const auto index = static_cast<std::uint32_t>(lock.GetBody().GetUserData());
            results.push_back({ { index, mImpl->mBodies.at(index).mGeneration },
                point(base + contact.mContactPointOn2), point(-contact.mPenetrationAxis.NormalizedOr(JPH::Vec3::sAxisZ())),
                contact.mPenetrationDepth });
        }
        return results;
    }

    std::optional<Hit> Scene::cast(const Query& query, const QueryFilter& filter, const Box* box) const
    {
        if (query.mVisual)
            throw std::invalid_argument("The comparison scene only supports physical queries");
        const auto start = position(query.mFrom);
        const auto end = position(query.mTo);
        const auto r = query.mRadius;
        const auto h = query.mHeight;
        if (!(r >= 0 && r <= 1e5f && h >= 0 && h <= 2e5f && (h == 0 || (r > 0 && (query.mCylinder || h >= 2 * r))))
            || ((query.mOverlap || query.mCylinder) && (r == 0 || h == 0)))
            throw std::invalid_argument("Invalid physics dimensions");
        if (!query.mOverlap && start == end)
            return {};

        const Impl::Filter accept(*mImpl, query, filter, box || r > 0);
        const auto& system = mImpl->mSystem;
        const auto& world = system.GetNarrowPhaseQuery();
        const JPH::Vec3 delta(end - start);
        const auto hit = [&](JPH::BodyID id, Point p, Point normal, float fraction) {
            JPH::BodyLockRead lock(system.GetBodyLockInterface(), id);
            if (!lock.Succeeded())
                throw std::logic_error("Lost a body during a single-threaded sweep");
            const auto& body = lock.GetBody();
            const auto index = static_cast<std::uint32_t>(body.GetUserData());
            // A horizontal side contact spans a vertical segment. Use the same interpolation
            // along the two support edges regardless of which endpoint GJK happened to return.
            if (query.mCylinder && delta.GetZ() == 0 && body.GetShape()->GetSubType() == JPH::EShapeSubType::Box
                && body.GetRotation().GetX() == 0 && body.GetRotation().GetY() == 0)
            {
                const auto& box = static_cast<const JPH::BoxShape&>(*body.GetShape());
                const double boxHalf = box.GetHalfExtent().GetZ() - box.GetConvexRadius();
                const double hullHalf = h / 2 - cylinderConvexRadius(query.mRadius, query.mHeight);
                const double offset = body.GetPosition().GetZ() - start.GetZ();
                if (std::abs(offset) < boxHalf + hullHalf)
                    p.mZ = static_cast<float>(start.GetZ() + offset * hullHalf / (hullHalf + boxHalf));
            }
            return Hit{ p, normal, fraction, mImpl->mBodies.at(index).mPlacement, { index, mImpl->mBodies[index].mGeneration } };
        };
        if (!box && r == 0)
        {
            const JPH::RRayCast ray(start, delta);
            JPH::RayCastSettings settings;
            settings.mBackFaceModeTriangles = JPH::EBackFaceMode::CollideWithBackFaces;
            settings.mTreatConvexAsSolid = false;
            JPH::ClosestHitCollisionCollector<JPH::CastRayCollector> collector;
            world.CastRay(ray, settings, collector, {}, {}, accept);
            if (!collector.HadHit())
                return {};
            const auto& result = collector.mHit;
            const auto p = ray.GetPointOnRay(result.mFraction);
            JPH::BodyLockRead lock(system.GetBodyLockInterface(), result.mBodyID);
            if (!lock.Succeeded())
                return {};
            auto normal = lock.GetBody().GetWorldSpaceSurfaceNormal(result.mSubShapeID2, p);
            if (normal.Dot(delta) > 0)
                normal = -normal;
            const auto index = static_cast<std::uint32_t>(lock.GetBody().GetUserData());
            return Hit{ point(p), point(normal), result.mFraction, mImpl->mBodies.at(index).mPlacement,
                { index, mImpl->mBodies[index].mGeneration } };
        }

        Resource::CollisionShape source;
        if (box)
            source.mRoot = *box;
        const auto shape = box ? buildShape(source) : queryHull(query);
        auto transform = JPH::RMat44::sTranslation(start);
        if (query.mCylinder || h > 2 * r)
        {
            // Map the native Y axis to Z without a rounded quarter-turn quaternion.
            transform.SetAxisY(JPH::Vec3::sAxisZ());
            transform.SetAxisZ(-JPH::Vec3::sAxisY());
        }
        const auto scale = JPH::Vec3::sReplicate(1);
        if (query.mOverlap)
        {
            if (query.mPenetrations)
            {
                JPH::CollideShapeSettings overlap;
                overlap.mBackFaceMode = JPH::EBackFaceMode::CollideWithBackFaces;
                JPH::AllHitCollisionCollector<JPH::CollideShapeCollector> contacts;
                world.CollideShape(shape, scale, transform, overlap, start, contacts, {}, {}, accept);
                for (const auto& contact : contacts.mHits)
                    if (contact.mPenetrationDepth > 0 && !contact.mPenetrationAxis.IsNearZero())
                        (*query.mPenetrations)(point(-contact.mPenetrationAxis.Normalized()), contact.mPenetrationDepth);
                return contacts.HadHit() ? std::optional<Hit>(Hit{}) : std::nullopt;
            }
            JPH::AnyHitCollisionCollector<JPH::CollideShapeCollector> collector;
            world.CollideShape(shape, scale, transform, {}, start, collector, {}, {}, accept);
            if (collector.HadHit())
                return Hit{};
            return {};
        }
        JPH::ShapeCastSettings settings;
        settings.mBackFaceModeTriangles = JPH::EBackFaceMode::CollideWithBackFaces;
        settings.mUseShrunkenShapeAndConvexRadius = true;
        // For a horizontal sweep starting inside a wall Jolt otherwise reports
        // the sweep direction as the penetration axis, even on departure.
        settings.mReturnDeepestPoint = !query.mCylinder || delta.GetZ() == 0;
        const auto sweep = JPH::RShapeCast::sFromWorldTransform(shape, scale, transform, delta);
        struct Collector final : JPH::ClosestHitCollisionCollector<JPH::CastShapeCollector>
        {
            JPH::Vec3 mMotion;
            bool mSphere;
            float mHalfHeight;
            float mConvexRadius;
            float mWalkable;
            float mTolerance;
            float mGroundTie = 0;
            std::optional<JPH::ShapeCastResult> mSteep;

            void AddHit(const JPH::ShapeCastResult& result) override
            {
                if (mHalfHeight > 0 && result.mFraction == 0)
                {
                    // Two-sided triangles can flip the axis to oppose an upward cast.
                    // Only orient it as support at the foot of the cylinder, including
                    // the rise of the rounded rim on a walkable slope.
                    const auto& axis = result.mPenetrationAxis;
                    const auto up = axis.GetZ() < 0 ? -axis : axis;
                    const auto normal = up.NormalizedOr(JPH::Vec3::sZero());
                    // Recovery ignores walls we are already leaving. A horizontal sweep
                    // must also be free to separate, while still collecting the opposite wall.
                    if (mMotion.GetZ() == 0 && normal.GetZ() <= mWalkable && result.mPenetrationDepth > 0
                        && axis.Dot(mMotion) < 0 && result.mContactPointOn2.Dot(mMotion) < 0)
                        return;
                    // A platform's vertical side can report a horizontal normal at its
                    // top edge, even when the contact lies on the cylinder's flat base.
                    // Only a straight lift separates from that edge unconditionally.
                    if (mMotion.GetZ() > 0 && mMotion.GetX() == 0 && mMotion.GetY() == 0 && axis.GetZ() == 0
                        && std::abs(result.mContactPointOn2.GetZ() + mHalfHeight) <= mTolerance
                        && result.mPenetrationDepth <= mTolerance)
                        return;
                    const float rimRise = mConvexRadius * (1 - normal.GetZ());
                    // At triangle edges the two reported points can be displaced
                    // from one another even along the contact normal. Compare the
                    // surface point to the analytical foot of our upright hull.
                    const float foot = -mHalfHeight + rimRise;
                    if (normal.GetZ() > mWalkable && up.Dot(mMotion) >= 0
                        && std::abs(result.mContactPointOn2.GetZ() - foot) <= mTolerance)
                        return; // Continue collecting obstructions beyond the initial contact.
                }

                // Points are relative to the sphere center at the sweep start.
                // Discard strictly separating overlaps before selecting the closest hit.
                if (mSphere && result.mFraction == 0 && result.mContactPointOn2.Dot(mMotion) < 0)
                    return;

                // A platform rim and its top can be hit at the same height. Keep the side
                // as a fallback, leaving just enough of the sweep to collect a tied floor.
                // Preserve Jolt's deepest-hit ordering for initial penetrations.
                if (mGroundTie > 0 && result.mFraction > 0
                    && -result.mPenetrationAxis.GetZ() <= mWalkable * result.mPenetrationAxis.Length())
                {
                    if (!mSteep || result.mFraction < mSteep->mFraction)
                    {
                        mSteep = result;
                        UpdateEarlyOutFraction(std::min(GetEarlyOutFraction(), result.mFraction + mGroundTie));
                    }
                    return;
                }
                JPH::ClosestHitCollisionCollector<JPH::CastShapeCollector>::AddHit(result);
            }
        } collector;
        collector.mMotion = delta;
        collector.mHalfHeight = query.mCylinder ? h / 2 : 0;
        collector.mConvexRadius = query.mCylinder ? cylinderConvexRadius(r, h) : 0;
        collector.mWalkable = std::cos(query.mMaxSlope * std::numbers::pi_v<float> / 180);
        collector.mTolerance = settings.mCollisionTolerance;
        if (query.mCylinder && delta.GetZ() < 0 && delta.GetX() == 0 && delta.GetY() == 0)
            collector.mGroundTie = settings.mCollisionTolerance / -delta.GetZ();
        // A ground-clearance or step probe can start at a rounded terrain edge.
        // Only allow extra clearance when rising straight off the supporting face.
        // The collector still tests every other face, including a low ceiling.
        if (query.mCylinder && delta.GetZ() > 0 && delta.GetX() == 0 && delta.GetY() == 0)
            collector.mTolerance = std::max(collector.mTolerance, query.mUpwardEscape);
        collector.mSphere = !box && !query.mCylinder && h <= 2 * r;
        world.CastShape(sweep, settings, start, collector, {}, {}, accept);
        // Include the exact box-face hits collected outside Jolt in the same comparison.
        if (const auto& steep = collector.mSteep)
        {
            const float limit = steep->mFraction + collector.mGroundTie;
            if ((!collector.HadHit() || collector.mHit.mFraction > limit)
                && (!accept.mFace || accept.mFace->mFraction > limit))
                return hit(steep->mBodyID2, point(start + steep->mContactPointOn2),
                    point(-steep->mPenetrationAxis.Normalized()), steep->mFraction);
        }
        if (!collector.HadHit() || (accept.mFace && accept.mFace->mFraction < collector.mHit.mFraction))
            return accept.mFace;
        const auto& result = collector.mHit;
        return hit(result.mBodyID2, point(start + result.mContactPointOn2),
            point(-result.mPenetrationAxis.Normalized()), result.mFraction);
    }
}
