#ifndef NUMIDIUM_MWPHYSICS_PTRHOLDER_H
#define NUMIDIUM_MWPHYSICS_PTRHOLDER_H

#include <components/misc/vector.hpp>
#include <components/physics/types.hpp>
#include <mutex>
#include <utility>



#include "../mwworld/ptr.hpp"

namespace MWPhysics
{
    class PtrHolder
    {
    public:
        explicit PtrHolder(const MWWorld::Ptr& ptr, const Misc::Vec3f& position)
            : mPtr(ptr)
            , mSimulationPosition(position)
            , mPosition(position)
            , mPreviousPosition(position)
        {
        }

        virtual ~PtrHolder() = default;
        PtrHolder(const PtrHolder&) = delete;
        PtrHolder& operator=(const PtrHolder&) = delete;

        void updatePtr(const MWWorld::Ptr& updated) { mPtr = updated; }

        MWWorld::Ptr getPtr() const { return mPtr; }

        // Owner identity survives reference replacement, but never address reuse.
        std::uint64_t identity() const { return mIdentity; }

        void setVelocity(Misc::Vec3f velocity) { mVelocity = velocity; }

        Misc::Vec3f velocity() { return std::exchange(mVelocity, Misc::Vec3f()); }

        void setSimulationPosition(const Misc::Vec3f& position) { mSimulationPosition = position; }

        Misc::Vec3f getSimulationPosition() const { return mSimulationPosition; }

        void setPosition(const Misc::Vec3f& position)
        {
            mPreviousPosition = mPosition;
            mPosition = position;
        }

        Misc::Vec3d getPosition() const { return mPosition; }

        Misc::Vec3d getPreviousPosition() const { return mPreviousPosition; }

    protected:
        MWWorld::Ptr mPtr;
        const std::uint64_t mIdentity = Physics::allocateBodyGeneration();
        Misc::Vec3f mVelocity;
        Misc::Vec3f mSimulationPosition;
        Misc::Vec3d mPosition;
        Misc::Vec3d mPreviousPosition;
    };
}

#endif
