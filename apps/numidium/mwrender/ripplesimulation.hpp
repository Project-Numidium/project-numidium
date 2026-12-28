#ifndef NUMIDIUM_MWRENDER_RIPPLESIMULATION_H
#define NUMIDIUM_MWRENDER_RIPPLESIMULATION_H

#include <array>
#include <osg/ref_ptr>
#include <span>

#include "../mwworld/ptr.hpp"

#include "ripples.hpp"

namespace osg
{
    class Group;
    class PositionAttitudeTransform;
}

namespace osgParticle
{
    class ParticleSystem;
}

namespace Resource
{
    class ResourceSystem;
}

namespace Fallback
{
    class Map;
}

namespace MWRender
{

    struct Emitter
    {
        MWWorld::ConstPtr mPtr;
        osg::Vec3f mLastEmitPosition;
        float mScale;
        float mForce;
        float mTimer;
    };

    class RippleSimulation
    {
    public:
        RippleSimulation(osg::Group* parent, Resource::ResourceSystem* resourceSystem);
        ~RippleSimulation();

        /// @param dt Time since the last frame
        void update(float dt);

        /// adds an emitter, position will be tracked automatically
        void addEmitter(const MWWorld::ConstPtr& ptr, float scale = 1.f, float force = 1.f);
        void removeEmitter(const MWWorld::ConstPtr& ptr);
        void updateEmitterPtr(const MWWorld::ConstPtr& old, const MWWorld::ConstPtr& ptr);
        void removeCell(const MWWorld::CellStore* store);

        void emitRipple(const osg::Vec3f& pos);

        /// Change the height of the water surface, thus moving all ripples with it
        void setWaterHeight(float height);

        /// Remove all active ripples
        void clear();

        std::span<const std::array<float, 3>> impulses() const { return mImpulses; }
        void setExternalSurface(bool enabled)
        {
            mExternalSurface = enabled;
            mImpulses.clear();
        }
        void setRipples(Ripples* ripples) { mRipples = ripples; }

    private:
        osg::ref_ptr<osg::Group> mParent;

        osg::ref_ptr<osgParticle::ParticleSystem> mParticleSystem;
        osg::ref_ptr<osg::PositionAttitudeTransform> mParticleNode;

        std::vector<Emitter> mEmitters;
        std::vector<std::array<float, 3>> mImpulses;

        bool mExternalSurface = false;
        Ripples* mRipples = nullptr;

        int mMaxNumberRipples;
    };

}

#endif
