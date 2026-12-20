#ifndef NUMIDIUM_MWPHYSICS_OBJECT_H
#define NUMIDIUM_MWPHYSICS_OBJECT_H

#include "collisionowner.hpp"

#include <functional>
#include <memory>
#include <mutex>
#include <optional>

#ifndef NUMIDIUM_JOLT_ONLY
#include <LinearMath/btTransform.h>
#endif
#include <osg/Matrixf>
#include <components/physics/navigation.hpp>
#include <components/physics/types.hpp>

namespace Resource
{
#ifdef NUMIDIUM_JOLT_ONLY
    class CollisionShapeInstance;
#else
    class BulletShapeInstance;
#endif
    struct CollisionShape;
}

namespace MWPhysics
{
    class PhysicsTaskScheduler;
#ifdef NUMIDIUM_JOLT_ONLY
    using ObjectShape = Resource::CollisionShapeInstance;
#else
    using ObjectShape = Resource::BulletShapeInstance;
#endif

    enum ScriptedCollisionType : char
    {
        ScriptedCollisionType_None = 0,
        ScriptedCollisionType_Actor = 1,
        // Note that this isn't 3, colliding with a player doesn't count as colliding with an actor
        ScriptedCollisionType_Player = 2
    };

    using GetNodeTransformRelativeToBase
        = std::function<std::optional<osg::Matrixf>(const MWWorld::Ptr& ptr, int nifRecordIndex)>;

    class Object final : public CollisionOwner
    {
    public:
        Object(const MWWorld::Ptr& ptr, std::shared_ptr<ObjectShape> shapeInstance,
            osg::Quat rotation, int collisionType, PhysicsTaskScheduler* scheduler);
        ~Object() override;

        Physics::NavigationInstance navigationInstance() const;
        Physics::Transform queryTransform() const;
        const Resource::CollisionShape& queryGeometry();
        osg::Matrixd navigationPose() const;
        bool hasPhysicalCollision() const;
        float lowestPoint() const;
        std::pair<osg::Vec3f, osg::Vec3f> doorConnectionPoints(float distance) const;
        bool intersectsLocalBounds(const osg::Vec3f& from, const osg::Vec3f& to) const;
        void setScale(float scale);
        void setRotation(osg::Quat quat);
        void updatePosition();
        void commitPositionChange();
#ifndef NUMIDIUM_JOLT_ONLY
        btTransform getTransform() const;
#endif
        /// Return solid flag. Not used by the object itself, true by default.
        bool isSolid() const;
        void setSolid(bool solid);
        bool isAnimated() const;
        /// @brief update object shape
        /// @return true if shape changed
        bool animateCollisionShapes(const GetNodeTransformRelativeToBase& getNodeTransform);
        bool collidedWith(ScriptedCollisionType type) const;
        void addCollision(ScriptedCollisionType type);
        void resetCollisions();

    private:
        std::shared_ptr<ObjectShape> mShapeInstance;
#ifndef NUMIDIUM_JOLT_ONLY
        std::shared_ptr<Resource::CollisionShape> mAnimatedGeometry;
#endif
        bool mSolid;
#ifdef NUMIDIUM_JOLT_ONLY
        osg::Vec3d mScale;
#else
        btVector3 mScale;
#endif
        osg::Vec3f mPosition;
        osg::Quat mRotation;
        bool mScaleUpdatePending = false;
        bool mTransformUpdatePending = false;
        mutable std::mutex mPositionMutex;
        PhysicsTaskScheduler* mTaskScheduler;
        char mCollidedWith;
    };
}

#endif
