#ifndef NUMIDIUM_MWPHYSICS_OBJECT_H
#define NUMIDIUM_MWPHYSICS_OBJECT_H

#include "collisionowner.hpp"
#include <components/misc/rotation.hpp>
#include <components/misc/vector.hpp>

#include <functional>
#include <memory>
#include <mutex>
#include <optional>

#include <components/physics/navigation.hpp>
#include <components/physics/types.hpp>

namespace Resource
{
    class CollisionShapeInstance;
    struct CollisionShape;
}

namespace MWPhysics
{
    class PhysicsTaskScheduler;
    using ObjectShape = Resource::CollisionShapeInstance;

    enum ScriptedCollisionType : char
    {
        ScriptedCollisionType_None = 0,
        ScriptedCollisionType_Actor = 1,
        // Note that this isn't 3, colliding with a player doesn't count as colliding with an actor
        ScriptedCollisionType_Player = 2
    };

    using GetNodeTransformRelativeToBase
        = std::function<std::optional<glm::mat4>(const MWWorld::Ptr& ptr, int nifRecordIndex)>;

    class Object final : public CollisionOwner
    {
    public:
        Object(const MWWorld::Ptr& ptr, std::shared_ptr<ObjectShape> shapeInstance, Misc::Rotation rotation,
            int collisionType, PhysicsTaskScheduler* scheduler);
        ~Object() override;

        Physics::NavigationInstance navigationInstance() const;
        Physics::Transform queryTransform() const;
        const Resource::CollisionShape& queryGeometry();
        glm::dmat4 navigationPose() const;
        bool hasPhysicalCollision() const;
        float lowestPoint() const;
        std::pair<Misc::Vec3f, Misc::Vec3f> doorConnectionPoints(float distance) const;
        bool intersectsLocalBounds(const Misc::Vec3f& from, const Misc::Vec3f& to) const;
        void setScale(float scale);
        void setRotation(Misc::Rotation quat);
        void updatePosition();
        void commitPositionChange();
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
        bool mSolid;
        Misc::Vec3d mScale;
        Misc::Vec3f mPosition;
        Misc::Rotation mRotation;
        bool mScaleUpdatePending = false;
        bool mTransformUpdatePending = false;
        mutable std::mutex mPositionMutex;
        PhysicsTaskScheduler* mTaskScheduler;
        char mCollidedWith;
    };
}

#endif
