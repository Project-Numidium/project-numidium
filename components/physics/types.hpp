#ifndef NUMIDIUM_COMPONENTS_PHYSICS_TYPES_HPP
#define NUMIDIUM_COMPONENTS_PHYSICS_TYPES_HPP

#include <cstdint>
#include <functional>

namespace Physics
{
    // Z up, in existing world units. Actor positions are feet unless a query specifies a hull center.
    struct Point
    {
        float mX = 0, mY = 0, mZ = 0;
        bool operator==(const Point&) const = default;
    };

    // Transient movement history, restored at the acknowledged prediction tick.
    struct RecoveryState
    {
        static constexpr unsigned int maxAttempts = 10;
        unsigned int mAttempts = 0;
        Point mLastPosition;
        bool operator==(const RecoveryState&) const = default;
    };

    using PenetrationSink = std::function<void(Point normal, float depth)>;

    struct ActorBounds
    {
        float mRadius = 16;
        float mHeight = 120;
        // Preserve the authored forward extent even for non-circular models.
        float mHalfDepth = mRadius;
        bool operator==(const ActorBounds&) const = default;
    };

    struct Occupant
    {
        Point mFeet;
        ActorBounds mBounds;
    };

    // Local-to-world orientation is an (x, y, z, w) quaternion. Keep game and network coordinates unchanged.
    struct Transform
    {
        Point mPosition;
        float mRotation[4] = { 0, 0, 0, 1 };
        bool operator==(const Transform&) const = default;
    };

    // The pose maps the original model coordinates of one rigid part to world space.
    struct RigidState
    {
        std::uint32_t mNode = 0;
        Transform mPose;
        Point mLinear;
        Point mAngular;
        bool mAwake = false;
        bool operator==(const RigidState&) const = default;
    };

    struct DynamicsSettings
    {
        float mGravity = 0;
        float mActorRadiusScale = 0;
        float mMaxPushSpeed = 0;
        bool mLayers[256]{};
        bool mSettle = false;
    };

    struct Pusher
    {
        Occupant mActor;
        Point mPrevious;
    };

    Transform interpolate(const Transform& from, const Transform& to, float progress);

    // Transient scene identity. Never use this as a placement, network or persistent ID.
    struct BodyHandle
    {
        std::uint32_t mIndex = 0;
        std::uint64_t mGeneration = 0;

        explicit operator bool() const { return mGeneration != 0; }
        bool operator==(const BodyHandle&) const = default;
    };

    // Each provider owns its index space for the lifetime of this generation.
    std::uint64_t allocateBodyGeneration();

    struct Bounds
    {
        Point mMin;
        Point mMax;
    };
}
#endif
