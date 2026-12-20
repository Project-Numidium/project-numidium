#include "physicssystem.hpp"
#include "clientqueries.hpp"
#include "workerqueries.hpp"

#ifdef NUMIDIUM_JOLT_ONLY
#include "../mwrender/collisiondebugdraw.hpp"
#else
#include "../mwrender/bulletdebugdraw.hpp"

#include <components/physics/cast.hpp>
#endif
#include <components/physics/worldqueries.hpp>

#include <algorithm>
#include <memory>
#include <vector>

#ifndef NUMIDIUM_JOLT_ONLY
#include <BulletCollision/BroadphaseCollision/btDbvtBroadphase.h>
#include <BulletCollision/CollisionDispatch/btCollisionObject.h>
#include <BulletCollision/CollisionDispatch/btCollisionWorld.h>
#include <BulletCollision/CollisionDispatch/btDefaultCollisionConfiguration.h>
#include <BulletCollision/CollisionShapes/btConeShape.h>
#include <BulletCollision/CollisionShapes/btSphereShape.h>
#include <BulletCollision/CollisionShapes/btStaticPlaneShape.h>

#include <LinearMath/btIDebugDraw.h>
#include <LinearMath/btQuickprof.h>
#include <LinearMath/btVector3.h>
#endif

#include <components/debug/debuglog.hpp>
#include <components/esm3/loadgmst.hpp>
#include <components/esm3/loadmgef.hpp>
#include <components/misc/convert.hpp>
#include <components/misc/resourcehelpers.hpp>
#include <components/misc/strings/conversion.hpp>
#ifdef NUMIDIUM_JOLT_ONLY
#include <components/resource/collisionshapemanager.hpp>
#include <components/resource/collisionshapeinstance.hpp>
#include <components/resource/scenemanager.hpp>
#else
#include <components/resource/bulletshapemanager.hpp>
#endif
#include <components/resource/resourcesystem.hpp>
#include <components/settings/values.hpp>

#include "../mwbase/environment.hpp"
#include "../mwbase/world.hpp"

#include "../mwmechanics/actorutil.hpp"
#include "../mwmechanics/creaturestats.hpp"
#include "../mwmechanics/movement.hpp"

#include "../mwworld/cellstore.hpp"
#include "../mwworld/esmstore.hpp"
#include "../mwworld/player.hpp"

#include "../mwworld/class.hpp"

#include "actor.hpp"
#include "collisiontype.hpp"

#ifndef NUMIDIUM_JOLT_ONLY
#include "closestnotmerayresultcallback.hpp"
#include "contacttestresultcallback.hpp"
#include "hasspherecollisioncallback.hpp"
#endif
#include "heightfield.hpp"
#include "movementsolver.hpp"
#include "mtphysics.hpp"
#include "object.hpp"
#include "projectile.hpp"

namespace
{
    void handleJump(const MWWorld::Ptr& ptr)
    {
        if (!ptr.getClass().isActor())
            return;
        if (ptr.getClass().getMovementSettings(ptr).mPosition[2] == 0)
            return;
        const bool isPlayer = (ptr == MWMechanics::getPlayer());
        // Advance acrobatics and set flag for GetPCJumping
        if (isPlayer)
        {
            ptr.getClass().skillUsageSucceeded(ptr, ESM::Skill::Acrobatics, ESM::Skill::Acrobatics_Jump);
            MWBase::Environment::get().getWorld()->getPlayer().setJumping(true);
        }

        // Decrease fatigue
        if (!isPlayer || !MWBase::Environment::get().getWorld()->getGodModeState())
        {
            const MWWorld::Store<ESM::GameSetting>& gmst
                = MWBase::Environment::get().getESMStore()->get<ESM::GameSetting>();
            const float fFatigueJumpBase = gmst.find("fFatigueJumpBase")->mValue.getFloat();
            const float fFatigueJumpMult = gmst.find("fFatigueJumpMult")->mValue.getFloat();
            const float normalizedEncumbrance = std::min(1.f, ptr.getClass().getNormalizedEncumbrance(ptr));
            const float fatigueDecrease = fFatigueJumpBase + normalizedEncumbrance * fFatigueJumpMult;
            MWMechanics::DynamicStat<float> fatigue = ptr.getClass().getCreatureStats(ptr).getFatigue();
            fatigue.setCurrent(fatigue.getCurrent() - fatigueDecrease);
            ptr.getClass().getCreatureStats(ptr).setFatigue(fatigue);
        }
        ptr.getClass().getMovementSettings(ptr).mPosition[2] = 0;
    }

}

namespace MWPhysics
{
    PhysicsSystem::PhysicsSystem(Resource::ResourceSystem* resourceSystem, osg::Group* debugRoot,
        GetNodeTransformRelativeToBase getNodeTransformRelativeToBase)
        : mPhysicsDt(1.f / 60.f)
#ifdef NUMIDIUM_JOLT_ONLY
        , mShapeManager(std::make_unique<Resource::CollisionShapeManager>(resourceSystem->getVFS(),
              *resourceSystem->getNifFileManager(), Settings::cells().mCacheExpiryDelay,
              [scenes = resourceSystem->getSceneManager()](VFS::Path::NormalizedView name) {
                  osg::ref_ptr<const osg::Node> node(scenes->getTemplate(name));
                  // OSG only exposes mutable traversal, but the importer reads the node.
                  return Resource::loadSceneCollision(*const_cast<osg::Node*>(node.get()), name);
              }))
#else
        , mShapeManager(std::make_unique<Resource::BulletShapeManager>(resourceSystem->getVFS(),
              resourceSystem->getSceneManager(), resourceSystem->getNifFileManager(),
              Settings::cells().mCacheExpiryDelay))
#endif
        , mResourceSystem(resourceSystem)
        , mDebugDrawEnabled(false)
        , mTimeAccum(0.0f)
        , mProjectileId(0)
        , mWaterHeight(0)
        , mWaterEnabled(false)
        , mDebugDrawer(std::make_unique<MWRender::DebugDrawer>(debugRoot))
        , mGetNodeTransformRelativeToBase(std::move(getNodeTransformRelativeToBase))
    {
        if (auto provider = Physics::WorldQueries::create("client"))
            mQueries = std::make_unique<ClientQueries<PtrHolder>>(
                std::move(provider), [this] { mTaskScheduler->waitForWorkers(); });
        mResourceSystem->addResourceManager(mShapeManager.get());

#ifdef NUMIDIUM_JOLT_ONLY
        if (!mQueries)
            throw std::logic_error("The graphical Jolt query provider was not installed");
#else
        mCollisionConfiguration = std::make_unique<btDefaultCollisionConfiguration>();
        mDispatcher = std::make_unique<btCollisionDispatcher>(mCollisionConfiguration.get());
        mBroadphase = std::make_unique<btDbvtBroadphase>();

        mCollisionWorld
            = std::make_unique<btCollisionWorld>(mDispatcher.get(), mBroadphase.get(), mCollisionConfiguration.get());

        // Don't update AABBs of all objects every frame. Most objects in MW are static, so we don't need this.
        // Should a "static" object ever be moved, we have to update its AABB manually using
        // DynamicsWorld::updateSingleAabb.
        mCollisionWorld->setForceUpdateAllAabbs(false);
#endif

        // Check if a user decided to override a physics system FPS
        if (const char* env = getenv("NUMIDIUM_PHYSICS_FPS"))
        {
            if (const auto physFramerate = Misc::StringUtils::toNumeric<float>(env);
                physFramerate.has_value() && *physFramerate > 0)
            {
                mPhysicsDt = 1.f / *physFramerate;
                Log(Debug::Warning) << "Warning: using custom physics framerate (" << *physFramerate << " FPS).";
            }
        }

#ifdef NUMIDIUM_JOLT_ONLY
        mTaskScheduler = std::make_unique<PhysicsTaskScheduler>(mPhysicsDt, mQueries.get());
#else
        mTaskScheduler = std::make_unique<PhysicsTaskScheduler>(
            mPhysicsDt, mCollisionWorld.get(), mQueries.get());
#endif
    }

    PhysicsSystem::~PhysicsSystem()
    {
        mResourceSystem->removeResourceManager(mShapeManager.get());

#ifndef NUMIDIUM_JOLT_ONLY
        if (mWaterCollisionObject)
            mTaskScheduler->removeCollisionObject(mWaterCollisionObject.get());
#endif

        mTaskScheduler->releaseSharedStates();
        mHeightFields.clear();
        mObjects.clear();
        mActors.clear();
        mProjectiles.clear();
    }

    std::shared_ptr<const void> PhysicsSystem::preloadCollision(VFS::Path::NormalizedView mesh, bool instance)
    {
#ifndef NUMIDIUM_JOLT_ONLY
        if (instance)
            return mShapeManager->cacheInstance(mesh);
#endif
        return mShapeManager->getShape(mesh);
    }

    bool PhysicsSystem::toggleDebugRendering()
    {
        mDebugDrawEnabled = !mDebugDrawEnabled;

#ifndef NUMIDIUM_JOLT_ONLY
        mCollisionWorld->setDebugDrawer(mDebugDrawEnabled ? mDebugDrawer.get() : nullptr);
#endif
        mDebugDrawer->setDebugMode(mDebugDrawEnabled);
        return mDebugDrawEnabled;
    }

    void PhysicsSystem::markAsNonSolid(const MWWorld::ConstPtr& ptr)
    {
        ObjectMap::iterator found = mObjects.find(ptr.mRef);
        if (found == mObjects.end())
            return;

        found->second->setSolid(false);
    }

    bool PhysicsSystem::isOnSolidGround(const MWWorld::Ptr& actor) const
    {
        const Actor* physactor = getActor(actor);
        if (!physactor || !physactor->getOnGround() || !physactor->getCollisionMode())
            return false;

        const auto obj = physactor->getStandingOnPtr();
        if (obj.isEmpty())
            return true; // assume standing on terrain (which is a non-object, so not collision tracked)

        ObjectMap::const_iterator foundObj = mObjects.find(obj.mRef);
        if (foundObj == mObjects.end())
            return false;

        if (!foundObj->second->isSolid())
            return false;

        return true;
    }

    namespace
    {
        Physics::Point clientPoint(const osg::Vec3f& p)
        {
            return { p.x(), p.y(), p.z() };
        }

        RayCastingResult clientResult(const std::optional<Physics::Hit>& hit, const PtrHolder* owner)
        {
            RayCastingResult result;
            if (hit)
            {
                result.mHit = true;
                result.mHitPos.set(hit->mPosition.mX, hit->mPosition.mY, hit->mPosition.mZ);
                result.mHitNormal.set(hit->mNormal.mX, hit->mNormal.mY, hit->mNormal.mZ);
                if (owner)
                    result.mHitObject = owner->getPtr();
            }
            return result;
        }
    }

    std::unique_ptr<WorkerQueries<PtrHolder>> PhysicsSystem::queryStep() const
    {
        if (!mQueries)
            return {};
        mTaskScheduler->waitForWorkers();
        syncQueryBodies(CollisionType_Actor | CollisionType_Projectile);
        return std::make_unique<WorkerQueries<PtrHolder>>(
            *mQueries, mWaterEnabled ? std::optional<float>(mWaterHeight) : std::nullopt);
    }

    void PhysicsSystem::syncQueryBodies(int mask) const
    {
        // Snapshot each worker-owned pose before entering the query provider. The provider's
        // filter only reads registrations and never acquires a simulation lock.
        if (mask & CollisionType_Actor)
        {
            for (const auto& [ref, actor] : mActors)
            {
                const auto [pose, half] = actor->queryState();
                mQueries->sync(*actor, CollisionType_Actor, actor->getCollisionMask(), pose, half,
                    actor->getCollisionShapeType() == DetourNavigator::CollisionShapeType::Cylinder);
            }
        }
        if (mask & CollisionType_Projectile)
        {
            for (const auto& [id, projectile] : mProjectiles)
                mQueries->sync(*projectile, CollisionType_Projectile, CollisionType_AnyPhysical,
                    { projectile->queryPosition() }, { projectile->radius(), 0, 0 });
        }
    }

    RayCastingResult PhysicsSystem::castRay(const osg::Vec3f& from, const osg::Vec3f& to,
        const std::vector<MWWorld::ConstPtr>& ignore, const std::vector<MWWorld::Ptr>& targets, int mask,
        int group) const
    {
        if (from == to)
        {
            RayCastingResult result;
            result.mHit = false;
            return result;
        }
#ifndef NUMIDIUM_JOLT_ONLY
        if (mQueries)
#endif
        {
            syncQueryBodies(mask);
            std::vector<const PtrHolder*> ignored;
            std::vector<const PtrHolder*> selected;
            for (const auto& ptr : ignore)
            {
                if (ptr.isEmpty())
                    continue;
                if (const auto* actor = getActor(ptr))
                    ignored.push_back(actor);
                else if (const auto* object = getObject(ptr))
                    ignored.push_back(object);
            }
            for (const auto& target : targets)
                if (const auto* actor = getActor(target))
                    selected.push_back(actor);
            const auto accept = [&](const PtrHolder* owner, int type) {
                return std::ranges::find(ignored, owner) == ignored.end()
                    && (type != CollisionType_Actor || selected.empty()
                        || std::ranges::find(selected, owner) != selected.end());
            };
            const PtrHolder* owner = nullptr;
            const auto hit = mQueries->cast({ clientPoint(from), clientPoint(to) }, mask, group, accept, owner,
                mWaterEnabled ? std::optional<float>(mWaterHeight) : std::nullopt);
            return clientResult(hit, owner);
        }
#ifndef NUMIDIUM_JOLT_ONLY
        btVector3 btFrom = Misc::Convert::toBullet(from);
        btVector3 btTo = Misc::Convert::toBullet(to);

        std::vector<const btCollisionObject*> ignoreList;
        std::vector<const btCollisionObject*> targetCollisionObjects;

        for (const auto& ptr : ignore)
        {
            if (!ptr.isEmpty())
            {
                const Actor* actor = getActor(ptr);
                if (actor)
                    ignoreList.push_back(actor->getCollisionObject());
                else
                {
                    const Object* object = getObject(ptr);
                    if (object)
                        ignoreList.push_back(object->getCollisionObject());
                }
            }
        }

        if (!targets.empty())
        {
            for (const MWWorld::Ptr& target : targets)
            {
                const Actor* actor = getActor(target);
                if (actor)
                    targetCollisionObjects.push_back(actor->getCollisionObject());
            }
        }

        ClosestNotMeRayResultCallback resultCallback(ignoreList, targetCollisionObjects, btFrom, btTo);
        resultCallback.m_collisionFilterGroup = group;
        resultCallback.m_collisionFilterMask = mask;

        mTaskScheduler->rayTest(btFrom, btTo, resultCallback);

        RayCastingResult result;
        result.mHit = resultCallback.hasHit();
        if (resultCallback.hasHit())
        {
            result.mHitPos = Misc::Convert::toOsg(resultCallback.m_hitPointWorld);
            result.mHitNormal = Misc::Convert::toOsg(resultCallback.m_hitNormalWorld);
            if (PtrHolder* ptrHolder = static_cast<PtrHolder*>(resultCallback.m_collisionObject->getUserPointer()))
                result.mHitObject = ptrHolder->getPtr();
        }
        return result;
#endif
    }

    std::optional<Physics::Hit> PhysicsSystem::castFiltered(
        const Physics::Query& query, int mask, const ObjectFilter& filter, MWWorld::Ptr& object) const
    {
#ifndef NUMIDIUM_JOLT_ONLY
        if (mQueries)
#endif
        {
            syncQueryBodies(mask);
            const auto accept = [&](const PtrHolder* owner, int) {
                return !filter || filter(owner ? owner->getPtr() : MWWorld::Ptr{});
            };
            const PtrHolder* owner = nullptr;
            auto hit = mQueries->cast(query, mask, 0xff, accept, owner);
            if (hit && !query.mOverlap)
                object = owner ? owner->getPtr() : MWWorld::Ptr{};
            return hit;
        }
#ifndef NUMIDIUM_JOLT_ONLY
        const auto ptr = [](const btCollisionObject& body) {
            const auto* holder = static_cast<const PtrHolder*>(body.getUserPointer());
            return holder ? holder->getPtr() : MWWorld::Ptr{};
        };
        const Physics::CollisionFilter accepts = [&](const btCollisionObject& body) { return filter(ptr(body)); };
        const btCollisionObject* closest = nullptr;
        auto hit = Physics::cast(*mTaskScheduler, query, mask, &accepts, &closest);
        if (closest)
        {
            object = ptr(*closest);
            hit->mBodyId.reset(); // Native Bullet indices are not server placement IDs.
        }
        return hit;
#endif
    }

    std::optional<Physics::Hit> PhysicsSystem::castWorld(const Physics::Query& query) const
    {
        const int mask = CollisionType_World | CollisionType_Door | CollisionType_HeightMap;
#ifndef NUMIDIUM_JOLT_ONLY
        if (mQueries)
#endif
        {
            const PtrHolder* owner = nullptr;
            auto hit = mQueries->cast(query, mask, 0xff, {}, owner);
            if (hit && !query.mOverlap)
                hit->mBodyId = std::numeric_limits<std::uint32_t>::max();
            return hit;
        }
#ifndef NUMIDIUM_JOLT_ONLY
        return Physics::cast(*mTaskScheduler, query, mask);
#endif
    }

    RayCastingResult PhysicsSystem::castSphere(
        const osg::Vec3f& from, const osg::Vec3f& to, float radius, int mask, int group) const
    {
#ifndef NUMIDIUM_JOLT_ONLY
        if (mQueries)
#endif
        {
            syncQueryBodies(mask);
            const PtrHolder* owner = nullptr;
            const auto hit = mQueries->cast({ clientPoint(from), clientPoint(to), radius }, mask, group, {}, owner,
                mWaterEnabled ? std::optional<float>(mWaterHeight) : std::nullopt);
            return clientResult(hit, owner);
        }
#ifndef NUMIDIUM_JOLT_ONLY
        btCollisionWorld::ClosestConvexResultCallback callback(
            Misc::Convert::toBullet(from), Misc::Convert::toBullet(to));
        callback.m_collisionFilterGroup = group;
        callback.m_collisionFilterMask = mask;

        btSphereShape shape(radius);
        const btQuaternion btrot = btQuaternion::getIdentity();

        mTaskScheduler->convexSweepTest(&shape, btTransform(btrot, Misc::Convert::toBullet(from)),
            btTransform(btrot, Misc::Convert::toBullet(to)), callback);

        RayCastingResult result;
        result.mHit = callback.hasHit();
        if (result.mHit)
        {
            result.mHitPos = Misc::Convert::toOsg(callback.m_hitPointWorld);
            result.mHitNormal = Misc::Convert::toOsg(callback.m_hitNormalWorld);
            if (auto* ptrHolder = static_cast<PtrHolder*>(callback.m_hitCollisionObject->getUserPointer()))
                result.mHitObject = ptrHolder->getPtr();
        }
        return result;
#endif
    }

    bool PhysicsSystem::getLineOfSight(const MWWorld::ConstPtr& actor1, const MWWorld::ConstPtr& actor2) const
    {
        if (actor1 == actor2)
            return true;

        const auto it1 = mActors.find(actor1.mRef);
        const auto it2 = mActors.find(actor2.mRef);
        if (it1 == mActors.end() || it2 == mActors.end())
            return false;

        return mTaskScheduler->getLineOfSight(it1->second, it2->second);
    }

    bool PhysicsSystem::isOnGround(const MWWorld::Ptr& actor)
    {
        Actor* physactor = getActor(actor);
        return physactor && physactor->getOnGround() && physactor->getCollisionMode();
    }

    bool PhysicsSystem::canMoveToWaterSurface(const MWWorld::ConstPtr& actor, const float waterlevel)
    {
        const auto* physactor = getActor(actor);
        if (!physactor)
            return false;
#ifdef NUMIDIUM_JOLT_ONLY
        return MovementSolver::canReachWater(*physactor, waterlevel, *queryStep());
#else
        if (auto step = queryStep())
            return MovementSolver::canReachWater(*physactor, waterlevel, *step);
        return physactor->canMoveToWaterSurface(waterlevel, mCollisionWorld.get());
#endif
    }

    osg::Vec3f PhysicsSystem::getHalfExtents(const MWWorld::ConstPtr& actor) const
    {
        const Actor* physactor = getActor(actor);
        if (physactor)
            return physactor->getHalfExtents();
        else
            return osg::Vec3f();
    }

    osg::Vec3f PhysicsSystem::getOriginalHalfExtents(const MWWorld::ConstPtr& actor) const
    {
        if (const Actor* physactor = getActor(actor))
            return physactor->getOriginalHalfExtents();
        else
            return osg::Vec3f();
    }

    osg::Vec3f PhysicsSystem::getRenderingHalfExtents(const MWWorld::ConstPtr& actor) const
    {
        const Actor* physactor = getActor(actor);
        if (physactor)
            return physactor->getRenderingHalfExtents();
        else
            return osg::Vec3f();
    }

    osg::BoundingBox PhysicsSystem::getBoundingBox(const MWWorld::ConstPtr& object) const
    {
        const Object* physobject = getObject(object);
        if (!physobject)
            return osg::BoundingBox();
#ifndef NUMIDIUM_JOLT_ONLY
        if (mQueries)
#endif
        {
            const auto [low, high] = mQueries->bounds(*physobject);
            return osg::BoundingBox(low.mX, low.mY, low.mZ, high.mX, high.mY, high.mZ);
        }
#ifndef NUMIDIUM_JOLT_ONLY
        btVector3 min, max;
        mTaskScheduler->getAabb(physobject->getCollisionObject(), min, max);
        return osg::BoundingBox(Misc::Convert::toOsg(min), Misc::Convert::toOsg(max));
#endif
    }

    osg::Vec3f PhysicsSystem::getCollisionObjectPosition(const MWWorld::ConstPtr& actor) const
    {
        const Actor* physactor = getActor(actor);
        if (physactor)
            return physactor->getCollisionObjectPosition();
        else
            return osg::Vec3f();
    }

    std::vector<ContactPoint> PhysicsSystem::getCollisionsPoints(
        const MWWorld::ConstPtr& ptr, int collisionGroup, int collisionMask) const
    {
        auto found = mObjects.find(ptr.mRef);
        if (found == mObjects.end())
            return {};

#ifndef NUMIDIUM_JOLT_ONLY
        if (mQueries)
#endif
        {
            syncQueryBodies(collisionMask);
            std::vector<ContactPoint> result;
            mQueries->contacts(*found->second, collisionMask, collisionGroup,
                [&](const PtrHolder& other, Physics::Point point, Physics::Point normal) {
                    result.push_back({ other.getPtr(), { point.mX, point.mY, point.mZ },
                        { normal.mX, normal.mY, normal.mZ } });
                });
            return result;
        }
#ifndef NUMIDIUM_JOLT_ONLY
        auto* me = found->second->getCollisionObject();
        ContactTestResultCallback resultCallback(me);
        resultCallback.m_collisionFilterGroup = collisionGroup;
        resultCallback.m_collisionFilterMask = collisionMask;
        mTaskScheduler->contactTest(me, resultCallback);
        return resultCallback.mResult;
#endif
    }

    std::vector<MWWorld::Ptr> PhysicsSystem::getCollisions(
        const MWWorld::ConstPtr& ptr, int collisionGroup, int collisionMask) const
    {
        std::vector<MWWorld::Ptr> actors;
        for (auto& [actor, point, normal] : getCollisionsPoints(ptr, collisionGroup, collisionMask))
            actors.emplace_back(actor);
        return actors;
    }

    osg::Vec3f PhysicsSystem::traceDown(const MWWorld::Ptr& ptr, const osg::Vec3f& position, float maxHeight)
    {
        ActorMap::iterator found = mActors.find(ptr.mRef);
        if (found == mActors.end())
            return ptr.getRefData().getPosition().asVec3();
#ifdef NUMIDIUM_JOLT_ONLY
        return MovementSolver::traceDown(ptr, position, found->second.get(), maxHeight, queryStep().get());
#else
        return MovementSolver::traceDown(
            ptr, position, found->second.get(), mCollisionWorld.get(), maxHeight, queryStep().get());
#endif
    }

    void PhysicsSystem::addHeightField(const float* heights, int x, int y, int size, int verts, float minH, float maxH,
        std::shared_ptr<const ESMTerrain::LandObject> holdObject)
    {
        if (mQueries)
        {
            removeHeightField(x, y);
            const auto count = static_cast<std::uint32_t>(verts);
            Resource::Heightfield field{ count, count, static_cast<float>(size) / (verts - 1),
                std::vector<float>(heights, heights + static_cast<std::ptrdiff_t>(verts) * verts), true };
            mTaskScheduler->waitForWorkers();
            mQueryTerrain[{ x, y }] = mQueries->world().addClientTerrain(field,
                { { static_cast<float>(x) * size, static_cast<float>(y) * size, 0 } });
        }
        mHeightFields[std::make_pair(x, y)] = std::make_unique<HeightField>(
            heights, x, y, size, verts, minH, maxH, std::move(holdObject), mTaskScheduler.get());
    }

    void PhysicsSystem::removeHeightField(int x, int y)
    {
        if (auto found = mQueryTerrain.find({ x, y }); found != mQueryTerrain.end())
        {
            mTaskScheduler->waitForWorkers();
            for (const auto handle : found->second)
                mQueries->world().remove(handle);
            mQueryTerrain.erase(found);
        }
        HeightFieldMap::iterator heightfield = mHeightFields.find(std::make_pair(x, y));
        if (heightfield != mHeightFields.end())
            mHeightFields.erase(heightfield);
    }

    const HeightField* PhysicsSystem::getHeightField(int x, int y) const
    {
        const auto heightField = mHeightFields.find(std::make_pair(x, y));
        if (heightField == mHeightFields.end())
            return nullptr;
        return heightField->second.get();
    }

    void PhysicsSystem::addObject(
        const MWWorld::Ptr& ptr, VFS::Path::NormalizedView mesh, osg::Quat rotation, int collisionType)
    {
        if (ptr.mRef->mData.mPhysicsPostponed)
            return;

        const VFS::Path::Normalized animationMesh = ptr.getClass().useAnim()
            ? Misc::ResourceHelpers::correctActorModelPath(mesh, mResourceSystem->getVFS())
            : VFS::Path::Normalized(mesh);
#ifdef NUMIDIUM_JOLT_ONLY
        auto geometry = mShapeManager->getShape(animationMesh);
        if (!geometry || !geometry->hasCollision())
            return;
        auto shapeInstance = std::make_shared<Resource::CollisionShapeInstance>(geometry);
#else
        std::shared_ptr<Resource::BulletShapeInstance> shapeInstance = mShapeManager->getInstance(animationMesh);
        if (!shapeInstance || !shapeInstance->mCollisionShape)
            return;
#endif

        assert(!getObject(ptr));

        // Override collision type based on shape content.
#ifdef NUMIDIUM_JOLT_ONLY
        switch (geometry->mVisualCollisionType)
#else
        switch (shapeInstance->mVisualCollisionType)
#endif
        {
            case Resource::VisualCollisionType::None:
                break;
            case Resource::VisualCollisionType::Default:
                collisionType = CollisionType_VisualOnly;
                break;
            case Resource::VisualCollisionType::Camera:
                collisionType = CollisionType_CameraOnly;
                break;
        }

        auto obj = std::make_shared<Object>(ptr, shapeInstance, rotation, collisionType, mTaskScheduler.get());
        if (!mObjects.emplace(ptr.mRef, obj).second)
            return;
        if (mQueries)
            mQueries->add(*obj, collisionType, CollisionType_Actor | CollisionType_HeightMap | CollisionType_Projectile,
                obj->queryGeometry(), obj->queryTransform(), ptr.getCellRef().getScale());

        if (obj->isAnimated())
            mAnimatedObjects.emplace(obj.get(), false);
    }

    void PhysicsSystem::updateQueryObject(Object& object, bool rebuild)
    {
        if (rebuild)
            mQueries->replace(object, object.queryGeometry(), object.queryTransform(), object.getPtr().getCellRef().getScale());
        else
            mQueries->move(object, object.queryTransform());
    }

    void PhysicsSystem::remove(const MWWorld::Ptr& ptr)
    {
        if (auto foundObject = mObjects.find(ptr.mRef); foundObject != mObjects.end())
        {
            if (mQueries)
                mQueries->remove(*foundObject->second);
            mAnimatedObjects.erase(foundObject->second.get());

            mObjects.erase(foundObject);
        }
        else if (auto foundActor = mActors.find(ptr.mRef); foundActor != mActors.end())
        {
            if (mQueries)
                mQueries->remove(*foundActor->second);
            mActors.erase(foundActor);
        }
    }

    void PhysicsSystem::removeProjectile(const int projectileId)
    {
        ProjectileMap::iterator foundProjectile = mProjectiles.find(projectileId);
        if (foundProjectile != mProjectiles.end())
        {
            if (mQueries)
                mQueries->remove(*foundProjectile->second);
            mProjectiles.erase(foundProjectile);
        }
    }

    void PhysicsSystem::updatePtr(const MWWorld::Ptr& old, const MWWorld::Ptr& updated)
    {
        if (auto foundObject = mObjects.find(old.mRef); foundObject != mObjects.end())
            foundObject->second->updatePtr(updated);
        else if (auto foundActor = mActors.find(old.mRef); foundActor != mActors.end())
            foundActor->second->updatePtr(updated);

        for (auto& [_, actor] : mActors)
        {
            if (actor->getStandingOnPtr() == old)
                actor->setStandingOnPtr(updated);
        }

        for (auto& [_, projectile] : mProjectiles)
        {
            if (projectile->getCaster() == old)
                projectile->setCaster(updated);
        }
    }

    Actor* PhysicsSystem::getActor(const MWWorld::Ptr& ptr)
    {
        ActorMap::iterator found = mActors.find(ptr.mRef);
        if (found != mActors.end())
            return found->second.get();
        return nullptr;
    }

    const Actor* PhysicsSystem::getActor(const MWWorld::ConstPtr& ptr) const
    {
        ActorMap::const_iterator found = mActors.find(ptr.mRef);
        if (found != mActors.end())
            return found->second.get();
        return nullptr;
    }

    const Object* PhysicsSystem::getObject(const MWWorld::ConstPtr& ptr) const
    {
        ObjectMap::const_iterator found = mObjects.find(ptr.mRef);
        if (found != mObjects.end())
            return found->second.get();
        return nullptr;
    }

    MWWorld::Ptr PhysicsSystem::placementPtr(std::uint32_t placement) const
    {
        const auto* owner = mQueries->resolve(placement);
        return owner ? owner->getPtr() : MWWorld::Ptr{};
    }

    Projectile* PhysicsSystem::getProjectile(int projectileId) const
    {
        ProjectileMap::const_iterator found = mProjectiles.find(projectileId);
        if (found != mProjectiles.end())
            return found->second.get();
        return nullptr;
    }

    void PhysicsSystem::updateScale(const MWWorld::Ptr& ptr)
    {
        if (auto foundObject = mObjects.find(ptr.mRef); foundObject != mObjects.end())
        {
            float scale = ptr.getCellRef().getScale();
            foundObject->second->setScale(scale);
            if (mQueries)
                updateQueryObject(*foundObject->second, true);
            mTaskScheduler->updateSingleAabb(foundObject->second);
        }
        else if (auto foundActor = mActors.find(ptr.mRef); foundActor != mActors.end())
        {
            foundActor->second->updateScale();
            mTaskScheduler->updateSingleAabb(foundActor->second);
        }
    }

    void PhysicsSystem::updateRotation(const MWWorld::Ptr& ptr, osg::Quat rotate, bool immediate)
    {
        if (auto foundObject = mObjects.find(ptr.mRef); foundObject != mObjects.end())
        {
            foundObject->second->setRotation(rotate);
            if (mQueries)
                updateQueryObject(*foundObject->second, false);
            mTaskScheduler->updateSingleAabb(foundObject->second, immediate);
        }
        else if (auto foundActor = mActors.find(ptr.mRef); foundActor != mActors.end())
        {
            if (!foundActor->second->isRotationallyInvariant())
            {
                foundActor->second->setRotation(rotate);
                mTaskScheduler->updateSingleAabb(foundActor->second, immediate);
            }
        }
    }

    void PhysicsSystem::updatePosition(const MWWorld::Ptr& ptr)
    {
        if (auto foundObject = mObjects.find(ptr.mRef); foundObject != mObjects.end())
        {
            foundObject->second->updatePosition();
            if (mQueries)
                updateQueryObject(*foundObject->second, false);
            mTaskScheduler->updateSingleAabb(foundObject->second);
        }
        else if (auto foundActor = mActors.find(ptr.mRef); foundActor != mActors.end())
        {
            foundActor->second->updatePosition();
            mTaskScheduler->updateSingleAabb(foundActor->second, true);
        }
    }

    void PhysicsSystem::addActor(const MWWorld::Ptr& ptr, VFS::Path::NormalizedView mesh)
    {
        const VFS::Path::Normalized animationMesh
            = Misc::ResourceHelpers::correctActorModelPath(mesh, mResourceSystem->getVFS());
        auto shape = mShapeManager->getShape(animationMesh);

        // Try to get shape from basic model as fallback for creatures
        if (!ptr.getClass().isNpc() && shape && shape->mCollisionBox.mExtents.length2() == 0)
        {
            if (animationMesh != mesh)
            {
                shape = mShapeManager->getShape(mesh);
            }
        }

        if (!shape)
            return;

        // check if Actor should spawn above water
        const MWMechanics::MagicEffects& effects = ptr.getClass().getCreatureStats(ptr).getMagicEffects();
        const bool canWaterWalk = effects.getOrDefault(ESM::MagicEffect::WaterWalking).getMagnitude() > 0;

        auto actor = std::make_shared<Actor>(
            ptr, *shape, mTaskScheduler.get(), canWaterWalk, Settings::game().mActorCollisionShapeType);

        mActors.emplace(ptr.mRef, std::move(actor));
    }

    int PhysicsSystem::addProjectile(
        const MWWorld::Ptr& caster, const osg::Vec3f& position, VFS::Path::NormalizedView mesh, bool computeRadius)
    {
#ifdef NUMIDIUM_JOLT_ONLY
        const auto shape = mShapeManager->getShape(mesh);
        const float radius = computeRadius && shape ? shape->mCollisionBox.mExtents.length() / 2.f : 1.f;
#else
        std::shared_ptr<Resource::BulletShapeInstance> shapeInstance = mShapeManager->getInstance(mesh);
        assert(shapeInstance);
        float radius = computeRadius ? shapeInstance->mCollisionBox.mExtents.length() / 2.f : 1.f;
#endif

        mProjectileId++;

        auto projectile = std::make_shared<Projectile>(caster, position, radius, mTaskScheduler.get(), this);
        mProjectiles.emplace(mProjectileId, std::move(projectile));

        return mProjectileId;
    }

    void PhysicsSystem::setCaster(int projectileId, const MWWorld::Ptr& caster)
    {
        const auto foundProjectile = mProjectiles.find(projectileId);
        assert(foundProjectile != mProjectiles.end());
        auto* projectile = foundProjectile->second.get();

        projectile->setCaster(caster);
    }

    bool PhysicsSystem::toggleCollisionMode()
    {
        ActorMap::iterator found = mActors.find(MWMechanics::getPlayer().mRef);
        if (found != mActors.end())
        {
            bool cmode = found->second->getCollisionMode();
            cmode = !cmode;
            found->second->enableCollisionMode(cmode);
            // NB: Collision body isn't disabled for vanilla TCL compatibility
            return cmode;
        }

        return false;
    }

    void PhysicsSystem::queueObjectMovement(const MWWorld::Ptr& ptr, const osg::Vec3f& velocity)
    {
        ActorMap::iterator found = mActors.find(ptr.mRef);
        if (found != mActors.end())
            found->second->setVelocity(velocity);
    }

    void PhysicsSystem::clearQueuedMovement()
    {
        for (const auto& [_, actor] : mActors)
        {
            actor->setVelocity(osg::Vec3f());
            actor->setInertialForce(osg::Vec3f());
        }
    }

    void PhysicsSystem::prepareSimulation(bool willSimulate, std::vector<Simulation>& simulations)
    {
        assert(simulations.empty());
        simulations.reserve(mActors.size() + mProjectiles.size());
        const MWBase::World* world = MWBase::Environment::get().getWorld();
        for (const auto& [ref, physicActor] : mActors)
        {
            if (!physicActor->isActive())
                continue;

            auto ptr = physicActor->getPtr();
            if (!ptr.getClass().isMobile(ptr))
                continue;

            const MWWorld::CellStore& cell = *ptr.getCell();
            const auto& stats = ptr.getClass().getCreatureStats(ptr);
            const MWMechanics::MagicEffects& effects = stats.getMagicEffects();

            float waterlevel = -std::numeric_limits<float>::max();
            bool waterCollision = false;
            if (cell.getCell()->hasWater())
            {
                waterlevel = cell.getWaterLevel();
                if (physicActor->getCollisionMode())
                    waterCollision = effects.getOrDefault(ESM::MagicEffect::WaterWalking).getMagnitude();
            }

            physicActor->setCanWaterWalk(waterCollision);

            // Slow fall reduces fall speed by a factor of (effect magnitude / 200)
            const float slowFall
                = 1.f - std::clamp(effects.getOrDefault(ESM::MagicEffect::SlowFall).getMagnitude() * 0.005f, 0.f, 1.f);
            const bool isPlayer = ptr == world->getPlayerConstPtr();
            const bool godmode = isPlayer && world->getGodModeState();
            const bool inert = stats.isDead()
                || (!godmode && stats.getMagicEffects().getOrDefault(ESM::MagicEffect::Paralyze).getModifier() > 0);

            simulations.emplace_back(ActorSimulation{
                physicActor, ActorFrameData{ *physicActor, inert, waterCollision, slowFall, waterlevel, isPlayer } });

            // if the simulation will run, a jump request will be fulfilled. Update mechanics accordingly.
            if (willSimulate)
                handleJump(ptr);
        }

        for (const auto& [id, projectile] : mProjectiles)
        {
            simulations.emplace_back(ProjectileSimulation{ projectile, ProjectileFrameData{ *projectile } });
        }
    }

    void PhysicsSystem::stepSimulation(float dt, bool skipSimulation, Misc::FrameClock::time_point statsEpoch,
        unsigned int frameNumber, Misc::FrameStats& stats)
    {
        for (auto& [animatedObject, changed] : mAnimatedObjects)
        {
            if (animatedObject->animateCollisionShapes(mGetNodeTransformRelativeToBase))
            {
                auto obj = mObjects.find(animatedObject->getPtr().mRef);
                assert(obj != mObjects.end());
                if (mQueries)
                    updateQueryObject(*obj->second, true);
                mTaskScheduler->updateSingleAabb(obj->second);
                changed = true;
            }
            else
            {
                changed = false;
            }
        }
        for (auto& [_, object] : mObjects)
            object->resetCollisions();

#if !defined(NUMIDIUM_JOLT_ONLY) && !defined(BT_NO_PROFILE)
        CProfileManager::Reset();
        CProfileManager::Increment_Frame_Counter();
#endif

        mTimeAccum += dt;

        if (skipSimulation)
            mTaskScheduler->resetSimulation(mActors);
        else
        {
            std::vector<Simulation>& simulations = mSimulations[mSimulationsCounter++ % mSimulations.size()];
            prepareSimulation(mTimeAccum >= mPhysicsDt, simulations);
            if (mQueries)
                mTaskScheduler->setStep(queryStep());
            // modifies mTimeAccum
            mTaskScheduler->applyQueuedMovements(mTimeAccum, simulations, statsEpoch, frameNumber, stats);
        }
    }

    void PhysicsSystem::moveActors()
    {
        auto* player = getActor(MWMechanics::getPlayer());
        const auto world = MWBase::Environment::get().getWorld();

        // copy new ptr position in temporary vector. player is handled separately as its movement might change active
        // cell.
        mActorsPositions.clear();
        if (!mActors.empty())
            mActorsPositions.reserve(mActors.size() - 1);
        for (const auto& [ptr, physicActor] : mActors)
        {
            if (physicActor.get() == player)
                continue;
            mActorsPositions.emplace_back(physicActor->getPtr(), physicActor->getSimulationPosition());
        }

        for (const auto& [ptr, pos] : mActorsPositions)
            world->moveObject(ptr, pos, false, false);

        if (player != nullptr)
            world->moveObject(player->getPtr(), player->getSimulationPosition(), false, false);
    }

    void PhysicsSystem::updateAnimatedCollisionShape(const MWWorld::Ptr& object)
    {
        ObjectMap::iterator found = mObjects.find(object.mRef);
        if (found != mObjects.end())
            if (found->second->animateCollisionShapes(mGetNodeTransformRelativeToBase))
            {
                if (mQueries)
                    updateQueryObject(*found->second, true);
                mTaskScheduler->updateSingleAabb(found->second);
            }
    }

    void PhysicsSystem::debugDraw()
    {
        if (mDebugDrawEnabled)
#ifdef NUMIDIUM_JOLT_ONLY
        {
            mTaskScheduler->waitForWorkers();
            syncQueryBodies(CollisionType_Actor | CollisionType_Projectile);
            mDebugDrawer->draw(mQueries->world(), mWaterEnabled ? std::optional<float>(mWaterHeight) : std::nullopt);
        }
#else
            mTaskScheduler->debugDraw();
#endif
    }

    bool PhysicsSystem::isActorStandingOn(const MWWorld::Ptr& actor, const MWWorld::ConstPtr& object) const
    {
        const auto physActor = mActors.find(actor.mRef);
        if (physActor != mActors.end())
            return physActor->second->getStandingOnPtr() == object;
        return false;
    }

    void PhysicsSystem::getActorsStandingOn(const MWWorld::ConstPtr& object, std::vector<MWWorld::Ptr>& out) const
    {
        for (const auto& [_, actor] : mActors)
        {
            if (actor->getStandingOnPtr() == object)
                out.emplace_back(actor->getPtr());
        }
    }

    bool PhysicsSystem::isObjectCollidingWith(const MWWorld::ConstPtr& object, ScriptedCollisionType type) const
    {
        auto found = mObjects.find(object.mRef);
        if (found != mObjects.end())
            return found->second->collidedWith(type);
        return false;
    }

    void PhysicsSystem::getActorsCollidingWith(const MWWorld::ConstPtr& object, std::vector<MWWorld::Ptr>& out) const
    {
        std::vector<MWWorld::Ptr> collisions = getCollisions(object, CollisionType_World, CollisionType_Actor);
        out.insert(out.end(), collisions.begin(), collisions.end());
    }

    void PhysicsSystem::disableWater()
    {
        if (mWaterEnabled)
        {
            mWaterEnabled = false;
#ifndef NUMIDIUM_JOLT_ONLY
            updateWater();
#endif
        }
    }

    void PhysicsSystem::enableWater(float height)
    {
        if (!mWaterEnabled || mWaterHeight != height)
        {
            mWaterEnabled = true;
            mWaterHeight = height;
#ifndef NUMIDIUM_JOLT_ONLY
            updateWater();
#endif
        }
    }

    void PhysicsSystem::setWaterHeight(float height)
    {
        if (mWaterHeight != height)
        {
            mWaterHeight = height;
#ifndef NUMIDIUM_JOLT_ONLY
            updateWater();
#endif
        }
    }

#ifndef NUMIDIUM_JOLT_ONLY
    void PhysicsSystem::updateWater()
    {
        if (mWaterCollisionObject)
        {
            mTaskScheduler->removeCollisionObject(mWaterCollisionObject.get());
        }

        if (!mWaterEnabled)
        {
            mWaterCollisionObject.reset();
            return;
        }

        mWaterCollisionObject = std::make_unique<btCollisionObject>();
        mWaterCollisionShape = std::make_unique<btStaticPlaneShape>(btVector3(0, 0, 1), mWaterHeight);
        mWaterCollisionObject->setCollisionShape(mWaterCollisionShape.get());
        mTaskScheduler->addCollisionObject(
            mWaterCollisionObject.get(), CollisionType_Water, CollisionType_Actor | CollisionType_Projectile);
    }
#endif

    bool PhysicsSystem::isAreaOccupiedByOtherActor(
        const MWWorld::LiveCellRefBase* actor, const osg::Vec3f& position, const float radius) const
    {
#ifndef NUMIDIUM_JOLT_ONLY
        if (mQueries)
#endif
        {
            for (const auto& [ref, other] : mActors)
                if (ref != actor && (other->getCollisionMask() & CollisionType_AnyPhysical)
                    && other->occupies(position, radius))
                    return true;
            return false;
        }
#ifndef NUMIDIUM_JOLT_ONLY
        const btCollisionObject* ignoredObject = nullptr;
        if (const auto it = mActors.find(actor); it != mActors.end())
            ignoredObject = it->second->getCollisionObject();
        const btVector3 bulletPosition = Misc::Convert::toBullet(position);
        const btVector3 aabbMin = bulletPosition - btVector3(radius, radius, radius);
        const btVector3 aabbMax = bulletPosition + btVector3(radius, radius, radius);
        const int mask = MWPhysics::CollisionType_Actor;
        const int group = MWPhysics::CollisionType_AnyPhysical;
        HasSphereCollisionCallback callback(bulletPosition, radius, mask, group, ignoredObject);
        mTaskScheduler->aabbTest(aabbMin, aabbMax, callback);
        return callback.getResult();
#endif
    }

    void PhysicsSystem::reportStats(unsigned int frameNumber, Misc::FrameStats& stats) const
    {
        stats.setAttribute(frameNumber, "Physics Actors", static_cast<double>(mActors.size()));
        stats.setAttribute(frameNumber, "Physics Objects", static_cast<double>(mObjects.size()));
        stats.setAttribute(frameNumber, "Physics Projectiles", static_cast<double>(mProjectiles.size()));
        stats.setAttribute(frameNumber, "Physics HeightFields", static_cast<double>(mHeightFields.size()));
    }

    void PhysicsSystem::reportCollision(const osg::Vec3f& position, const osg::Vec3f& normal)
    {
#ifdef NUMIDIUM_JOLT_ONLY
        if (mDebugDrawEnabled)
            mDebugDrawer->contact(position, normal);
#else
        reportCollision(Misc::Convert::toBullet(position), Misc::Convert::toBullet(normal));
    }

    void PhysicsSystem::reportCollision(const btVector3& position, const btVector3& normal)
    {
        if (mDebugDrawEnabled)
            mDebugDrawer->drawContactPoint(position, normal, 0, 0, btVector3(1, 0, 0));
#endif
    }

    ActorFrameData::ActorFrameData(
        Actor& actor, bool inert, bool waterCollision, float slowFall, float waterlevel, bool isPlayer)
        : mPosition()
#ifndef NUMIDIUM_JOLT_ONLY
        , mStandingOn(nullptr)
#endif
        , mOwner(&actor)
        , mIsOnGround(actor.getOnGround())
        , mIsOnSlope(actor.getOnSlope())
        , mWalkingOnWater(false)
        , mInert(inert)
#ifndef NUMIDIUM_JOLT_ONLY
        , mCollisionObject(actor.getCollisionObject())
#endif
        , mSwimLevel(waterlevel
              - (actor.getRenderingHalfExtents().z() * 2
                  * MWBase::Environment::get()
                        .getESMStore()
                        ->get<ESM::GameSetting>()
                        .find("fSwimHeightScale")
                        ->mValue.getFloat()))
        , mSlowFall(slowFall)
        , mRotation()
        , mMovement(actor.velocity())
        , mWaterlevel(waterlevel)
        , mHalfExtentsZ(actor.getHalfExtents().z())
        , mOldHeight(0)
        , mStuckFrames(0)
        , mFlying(MWBase::Environment::get().getWorld()->isFlying(actor.getPtr()))
        , mWasOnGround(actor.getOnGround())
        , mIsAquatic(actor.getPtr().getClass().isPureWaterCreature(actor.getPtr()))
        , mWaterCollision(waterCollision)
        , mSkipCollisionDetection(!actor.getCollisionMode())
        , mIsPlayer(isPlayer)
    {
    }

    ProjectileFrameData::ProjectileFrameData(Projectile& projectile)
        : mPosition(projectile.getPosition())
        , mMovement(projectile.velocity())
#ifndef NUMIDIUM_JOLT_ONLY
        , mCaster(projectile.getCasterCollisionObject())
        , mCollisionObject(projectile.getCollisionObject())
#endif
        , mProjectile(&projectile)
    {
    }

    WorldFrameData::WorldFrameData()
        : mIsInStorm(MWBase::Environment::get().getWorld()->isInStorm())
        , mStormDirection(MWBase::Environment::get().getWorld()->getStormDirection())
    {
    }

    LOSRequest::LOSRequest(const std::weak_ptr<Actor>& a1, const std::weak_ptr<Actor>& a2)
        : mResult(false)
        , mStale(false)
        , mAge(0)
    {
        // we use raw actor pointer pair to uniquely identify request
        // sort the pointer value in ascending order to not duplicate equivalent requests, eg. getLOS(A, B) and
        // getLOS(B, A)
        auto* raw1 = a1.lock().get();
        auto* raw2 = a2.lock().get();
        assert(raw1 != raw2);
        if (raw1 < raw2)
        {
            mActors = { a1, a2 };
            mRawActors = { raw1, raw2 };
        }
        else
        {
            mActors = { a2, a1 };
            mRawActors = { raw2, raw1 };
        }
    }

    bool operator==(const LOSRequest& lhs, const LOSRequest& rhs) noexcept
    {
        return lhs.mRawActors == rhs.mRawActors;
    }
}
