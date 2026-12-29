#ifndef NUMIDIUM_MWPHYSICS_ACTOR_H
#define NUMIDIUM_MWPHYSICS_ACTOR_H

#include <components/misc/rotation.hpp>
#include <components/misc/vector.hpp>
#include <memory>
#include <mutex>

#include "occupancy.hpp"
#include "collisionowner.hpp"

#include <components/physics/types.hpp>

#include <components/detournavigator/collisionshapetype.hpp>



namespace Resource
{
    struct CollisionShape;
}

namespace MWPhysics
{
    class PhysicsTaskScheduler;
    using ActorShape = Resource::CollisionShape;

    class Actor final : public CollisionOwner
    {
    public:
        Actor(const MWWorld::Ptr& ptr, const ActorShape& shape, PhysicsTaskScheduler* scheduler,
            bool canWaterWalk, DetourNavigator::CollisionShapeType collisionShapeType);
        ~Actor() override;

        Actor(const Actor&) = delete;

        Actor& operator=(const Actor&) = delete;

        /**
         * Sets the collisionMode for this actor. If disabled, the actor can fly and clip geometry.
         */
        void enableCollisionMode(bool collision);

        bool getCollisionMode() const { return mInternalCollisionMode; }


        /**
         * Enables or disables the *external* collision body. If disabled, other actors will not collide with this
         * actor.
         */
        void enableCollisionBody(bool collision);

        void updateScale();
        void setRotation(Misc::Rotation quat);

        /**
         * Return true if the collision shape looks the same no matter how its Z rotated.
         */
        bool isRotationallyInvariant() const;

        /**
         * Used by the physics simulation to store the simulation result. Used in conjunction with mWorldPosition
         * to account for e.g. scripted movements
         */
        void setSimulationPosition(const Misc::Vec3f& position);

        void updateCollisionObjectPosition();
        int getCollisionMask() const;
        bool occupies(const Misc::Vec3f& point, float radius) const;
        std::pair<Physics::Transform, Physics::Point> queryState() const;

        /**
         * Returns the half extents of the collision body (scaled according to collision scale)
         */
        Misc::Vec3f getHalfExtents() const;

        /**
         * Returns the half extents of the collision body (not scaled)
         */
        Misc::Vec3f getOriginalHalfExtents() const;

        /**
         * Returns the position of the collision body
         * @note The collision shape's origin is in its center, so the position returned can be described as center of
         * the actor collision box in world space.
         */
        Misc::Vec3f getCollisionObjectPosition() const;

        /**
         * Store the current position into mPreviousPosition, then move to this position.
         * Returns true if the new position is different.
         */
        bool setPosition(const Misc::Vec3f& position);

        // force set actor position to be as in Ptr::RefData
        void updatePosition();

        // register a position offset that will be applied during simulation.
        void adjustPosition(const Misc::Vec3f& offset);

        // apply position offset. Can't be called during simulation
        Misc::Vec3f applyOffsetChange();

        /**
         * Returns the half extents of the collision body (scaled according to rendering scale)
         * @note The reason we need this extra method is because of an inconsistency in MW - NPC race scales aren't
         * applied to the collision shape, most likely to make environment collision testing easier. However in some
         * cases (swimming level) we want the actual scale.
         */
        Misc::Vec3f getRenderingHalfExtents() const;

        /**
         * Sets the current amount of inertial force (incl. gravity) affecting this physic actor
         */
        void setInertialForce(const Misc::Vec3f& force);

        /**
         * Gets the current amount of inertial force (incl. gravity) affecting this physic actor
         */
        const Misc::Vec3f& getInertialForce() const { return mForce; }

        void setOnGround(bool grounded);

        bool getOnGround() const { return mOnGround; }

        void setOnSlope(bool slope);

        bool getOnSlope() const { return mOnSlope; }

        /// Sets whether this actor should be able to collide with the water surface
        void setCanWaterWalk(bool waterWalk);

        /// Sets whether this actor has been walking on the water surface in the last frame
        void setWalkingOnWater(bool walkingOnWater);
        bool isWalkingOnWater() const;

        MWWorld::Ptr getStandingOnPtr() const;
        void setStandingOnPtr(const MWWorld::Ptr& ptr);

        unsigned int getStuckFrames() const { return mStuckFrames; }
        void setStuckFrames(unsigned int frames) { mStuckFrames = frames; }

        const Misc::Vec3f& getLastStuckPosition() const { return mLastStuckPosition; }
        void setLastStuckPosition(Misc::Vec3f position) { mLastStuckPosition = position; }

        bool isActive() const { return mActive; }

        void setActive(bool value) { mActive = value; }

        DetourNavigator::CollisionShapeType getCollisionShapeType() const { return mCollisionShapeType; }

    private:
        MWWorld::Ptr mStandingOnPtr;
        /// Removes then re-adds the collision object to the dynamics world
        void updateCollisionMask();

        /// Returns the mesh translation, scaled and rotated as necessary
        Misc::Vec3f getScaledMeshTranslation() const;

        bool mCanWaterWalk;
        bool mWalkingOnWater;

        bool mRotationallyInvariant;

        DetourNavigator::CollisionShapeType mCollisionShapeType;

        Misc::Vec3f mMeshTranslation;
        Misc::Vec3f mOriginalHalfExtents;
        Misc::Vec3f mHalfExtents;
        Misc::Vec3f mRenderingHalfExtents;
        Misc::Rotation mRotation;

        Misc::Vec3f mScale;
        Misc::Vec3f mPositionOffset;
        bool mSkipSimulation = true;
        mutable std::mutex mPositionMutex;
        Physics::Transform mQueryPose;
        Physics::Point mQueryHalfExtents;
        Occupancy mOccupancy;

        unsigned int mStuckFrames;
        Misc::Vec3f mLastStuckPosition;

        Misc::Vec3f mForce;
        bool mOnGround;
        bool mOnSlope;
        bool mInternalCollisionMode;
        bool mExternalCollisionMode;
        bool mActive;

        PhysicsTaskScheduler* mTaskScheduler;

        inline void updateScaleUnsafe();

        inline void updateCollisionObjectPositionUnsafe();
    };

}

#endif
