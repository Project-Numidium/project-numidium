#ifndef NUMIDIUM_COMPONENTS_PHYSICS_CHARACTER_HPP
#define NUMIDIUM_COMPONENTS_PHYSICS_CHARACTER_HPP

#include "types.hpp"
#include <components/misc/vector.hpp>

#include <components/misc/constants.hpp>


#include <limits>

namespace Physics
{
    struct CharacterSettings
    {
        float mRadius = 16;
        float mHeight = 120;
        float mStepUp = Constants::sStepSizeUp;
        float mStepDown = 62;
        float mMaxSlope = Constants::sMaxSlope;
        float mGroundOffset = 1;
        float mCollisionMargin = 0.2f;
        float mGravity = Constants::GravityUnits;
        float mMaxFallSpeed = Constants::MaxFallSpeed;
        bool mExtraSteps = false;
        float mEyeHeight = 0; // Zero uses the actor's full height.
        float mSpawnLift = 0;
        float mSpawnDrop = 0; // Positive selects a fixed entry point with a bounded floor search.
        float mOccupiedSpawnRadius = 0; // Search only when another actor occupies a fixed start.
        float mUpwardEscape = 0; // Maximum foot contact error for a straight upward sweep, in world units.
    };

    struct CharacterHit
    {
        Misc::Vec3f mEndPos;
        Misc::Vec3f mPlaneNormal{ 0, 0, 1 };
        Misc::Vec3f mHitPoint;
        float mFraction = 1;
        bool mActor = false;
        bool mWater = false;
        BodyHandle mObject{};
    };

    // Sweeps use hull centers. The game adapter keeps its collision filters and contact notifications.
    class CharacterWorld
    {
    public:
        virtual ~CharacterWorld() = default;
        virtual CharacterHit sweep(const Misc::Vec3f& from, const Misc::Vec3f& to, bool shortTrace = false) const = 0;
        // Solid environment only, excluding other actors and projectiles.
        virtual void penetrations(const Misc::Vec3f&, const PenetrationSink&) const {}
        virtual void contact(const CharacterHit&) const {}
    };

    struct CharacterMotion
    {
        Misc::Vec3f mPosition; // feet
        Misc::Vec3f mInertia;
        bool mIsOnGround = false;
        bool mIsOnSlope = false;
        bool mFlying = false;
        float mSwimLevel = std::numeric_limits<float>::lowest();
        float mSlowFall = 1;
        bool mIsAquatic = false;
        float mWaterlevel = 0;
        bool mStuck = false;
        bool mWalkingOnWater = false;
        BodyHandle mStandingOn{};
    };

    bool isStepTransition(const CharacterWorld& world, const CharacterSettings& settings, const Misc::Vec3f& from,
        const CharacterHit& support);

    void recoverCharacter(const CharacterWorld& world, const CharacterSettings& settings, CharacterMotion& actor,
        RecoveryState& state, const Misc::Vec3f& movement, float yaw, float pitch);

    Misc::Vec3f characterVelocity(CharacterMotion& actor, const Misc::Vec3f& movement, float yaw, float pitch);

    void moveCharacter(const CharacterWorld& world, const CharacterSettings& settings, CharacterMotion& actor,
        Misc::Vec3f velocity, float time);
}
#endif
