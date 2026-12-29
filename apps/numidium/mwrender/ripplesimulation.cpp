#include "ripplesimulation.hpp"
#include <components/misc/vector.hpp>

#include <algorithm>
#include <cmath>

#include "../mwbase/environment.hpp"
#include "../mwbase/world.hpp"

#include "../mwmechanics/actorutil.hpp"

namespace MWRender
{
    void RippleSimulation::update(float dt)
    {
        for (auto& impulse : mImpulses)
            impulse[2] += dt;
        std::erase_if(mImpulses, [](const auto& impulse) { return impulse[2] >= 2.f; });
        const MWBase::World* world = MWBase::Environment::get().getWorld();
        for (Emitter& emitter : mEmitters)
        {
            emitter.mTimer -= dt;
            MWWorld::ConstPtr& ptr = emitter.mPtr;
            if (ptr == MWBase::Environment::get().getWorld()->getPlayerPtr())
            {
                // fetch a new ptr (to handle cell change etc)
                // for non-player actors this is done in updateObjectCell
                ptr = MWBase::Environment::get().getWorld()->getPlayerPtr();
            }

            Misc::Vec3f currentPos(ptr.getRefData().getPosition().asVec3());

            bool shouldEmit = (world->isUnderwater(ptr.getCell(), currentPos) && !world->isSubmerged(ptr))
                || world->isWalkingOnWater(ptr);

            if (!shouldEmit)
            {
                emitter.mTimer = 0.f;
            }
            else if (emitter.mTimer <= 0.f || (currentPos - emitter.mLastEmitPosition).length() > 10)
            {
                emitter.mLastEmitPosition = currentPos;
                emitter.mTimer = 1.5f;

                currentPos.z() = mHeight;

                emitRipple(currentPos);
            }
        }
    }

    void RippleSimulation::addEmitter(const MWWorld::ConstPtr& ptr, float scale, float force)
    {
        Emitter newEmitter;
        newEmitter.mPtr = ptr;
        newEmitter.mScale = scale;
        newEmitter.mForce = force;
        newEmitter.mLastEmitPosition = Misc::Vec3f(0, 0, 0);
        newEmitter.mTimer = 0.f;
        mEmitters.push_back(newEmitter);
    }

    void RippleSimulation::removeEmitter(const MWWorld::ConstPtr& ptr)
    {
        for (std::vector<Emitter>::iterator it = mEmitters.begin(); it != mEmitters.end(); ++it)
        {
            if (it->mPtr == ptr)
            {
                mEmitters.erase(it);
                return;
            }
        }
    }

    void RippleSimulation::updateEmitterPtr(const MWWorld::ConstPtr& old, const MWWorld::ConstPtr& ptr)
    {
        for (std::vector<Emitter>::iterator it = mEmitters.begin(); it != mEmitters.end(); ++it)
        {
            if (it->mPtr == old)
            {
                it->mPtr = ptr;
                return;
            }
        }
    }

    void RippleSimulation::removeCell(const MWWorld::CellStore* store)
    {
        for (std::vector<Emitter>::iterator it = mEmitters.begin(); it != mEmitters.end();)
        {
            if ((it->mPtr.isInCell() && it->mPtr.getCell() == store) && it->mPtr != MWMechanics::getPlayer())
            {
                it = mEmitters.erase(it);
            }
            else
                ++it;
        }
    }

    void RippleSimulation::emitRipple(const Misc::Vec3f& pos)
    {
        if (std::abs(pos.z() - mHeight) < 20)
        {
            // Continuous emitters can report the same contact every frame.
            // Keep a bounded, simulation-time history for analytic wave fronts.
            if (std::none_of(mImpulses.begin(), mImpulses.end(), [&](const auto& impulse) {
                    return impulse[2] < .12f && std::hypot(impulse[0] - pos.x(), impulse[1] - pos.y()) < 6.f;
                }))
            {
                if (mImpulses.size() == 32)
                    mImpulses.erase(mImpulses.begin());
                mImpulses.push_back({ pos.x(), pos.y(), 0.f });
            }
        }
    }

    void RippleSimulation::setWaterHeight(float height)
    {
        mHeight = height;
    }

    void RippleSimulation::clear()
    {
        mImpulses.clear();
    }

}
