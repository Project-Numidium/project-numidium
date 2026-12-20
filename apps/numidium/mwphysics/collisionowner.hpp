#ifndef NUMIDIUM_MWPHYSICS_COLLISIONOWNER_H
#define NUMIDIUM_MWPHYSICS_COLLISIONOWNER_H

#include "ptrholder.hpp"

#ifndef NUMIDIUM_JOLT_ONLY
#include <BulletCollision/CollisionDispatch/btCollisionObject.h>
#include <memory>
#endif

namespace MWPhysics
{
#ifdef NUMIDIUM_JOLT_ONLY
    using CollisionOwner = PtrHolder;
#else
    // Only the comparison build needs a native collision object alongside a game owner.
    class CollisionOwner : public PtrHolder
    {
    public:
        using PtrHolder::PtrHolder;
        btCollisionObject* getCollisionObject() const { return mCollisionObject.get(); }

    protected:
        std::unique_ptr<btCollisionObject> mCollisionObject;
    };
#endif
}

#endif
