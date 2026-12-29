#ifndef NUMIDIUM_MWRENDER_RIPPLESIMULATION_H
#define NUMIDIUM_MWRENDER_RIPPLESIMULATION_H

#include <array>
#include <components/misc/vector.hpp>
#include <span>
#include <vector>

#include "../mwworld/ptr.hpp"

namespace MWRender
{

    struct Emitter
    {
        MWWorld::ConstPtr mPtr;
        Misc::Vec3f mLastEmitPosition;
        float mScale;
        float mForce;
        float mTimer;
    };

    class RippleSimulation
    {
    public:
        /// @param dt Time since the last frame
        void update(float dt);

        /// adds an emitter, position will be tracked automatically
        void addEmitter(const MWWorld::ConstPtr& ptr, float scale = 1.f, float force = 1.f);
        void removeEmitter(const MWWorld::ConstPtr& ptr);
        void updateEmitterPtr(const MWWorld::ConstPtr& old, const MWWorld::ConstPtr& ptr);
        void removeCell(const MWWorld::CellStore* store);

        void emitRipple(const Misc::Vec3f& pos);

        /// Change the height of the water surface, thus moving all ripples with it
        void setWaterHeight(float height);

        /// Remove all active ripples
        void clear();

        std::span<const std::array<float, 3>> impulses() const { return mImpulses; }

    private:
        float mHeight = 0;
        std::vector<Emitter> mEmitters;
        std::vector<std::array<float, 3>> mImpulses;
    };

}

#endif
