#ifndef NUMIDIUM_COMPONENTS_LUAV2_MOVEMENTTYPES_H
#define NUMIDIUM_COMPONENTS_LUAV2_MOVEMENTTYPES_H

#include <components/physics/query.hpp>

namespace LuaV2
{
    struct MovementDelta
    {
        double mX = 0;
        double mY = 0;
        double mZ = 0;
        Physics::Point mInertia;
        bool mGrounded = false;
        float mFatigue = -1;
        bool mFlying = false;
        Physics::RecoveryState mRecovery;
        float mVerticalDelta = 0; // Physics only, excluding penetration recovery.
        bool mLaunched = false;
    };

    enum class Stance : unsigned char
    {
        Relaxed,
        Weapon,
        Spell
    };

    // Input for one simulation step. Identity and elapsed time come from the server.
    struct Movement
    {
        float mForward = 0;
        float mRight = 0;
        bool mRun = false;
        bool mSneak = false;
        bool mJump = false;
        float mYaw = 0;
        float mPitch = 0;
        bool mHasFacing = false;
        Stance mStance = Stance::Relaxed;
        // Persist the player's preferred view independently of temporary camera modes.
        bool mThirdPerson = false;
        bool mBlocking = false;

        bool valid() const;
    };
}

#endif
