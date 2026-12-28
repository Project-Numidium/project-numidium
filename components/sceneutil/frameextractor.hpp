#ifndef NUMIDIUM_COMPONENTS_SCENEUTIL_FRAMEEXTRACTOR_HPP
#define NUMIDIUM_COMPONENTS_SCENEUTIL_FRAMEEXTRACTOR_HPP

#include "morphgeometry.hpp"
#include "riggeometry.hpp"
#include "skeleton.hpp"
#include <components/misc/convert.hpp>
#include <components/render/particles.hpp>

#include <osg/Geometry>
#include <osgParticle/ParticleProcessor>
#include <osgParticle/ParticleSystem>
#include <osgParticle/ParticleSystemUpdater>

#include <span>
#include <vector>

namespace SceneUtil
{
    // One instance per traversal path. The retained drawable owns the source geometry
    // and skin. Only the palette, positions and world matrix change on a simulation tick.
    class MeshInstance
    {
        osg::ref_ptr<osg::Drawable> mSource;
        RigGeometry* mRig = nullptr;
        MorphGeometry* mMorph = nullptr;

    public:
        std::vector<glm::mat4> mPose;
        std::vector<osg::Vec3f> mVertices;

        void bind(osg::Drawable& drawable)
        {
            mSource = &drawable;
            mRig = dynamic_cast<RigGeometry*>(&drawable);
            mMorph = dynamic_cast<MorphGeometry*>(&drawable);
            mPose.resize(mRig ? mRig->skin().mBones.size() : 0);
            mVertices.clear();
            if (mMorph)
            {
                const auto* mesh = geometry();
                const auto* vertices = mesh ? dynamic_cast<const osg::Vec3Array*>(mesh->getVertexArray()) : nullptr;
                if (vertices)
                    mVertices.assign(vertices->begin(), vertices->end());
            }
        }

        osg::Geometry* geometry() const
        {
            if (mRig)
                return mRig->getSourceGeometry().get();
            if (mMorph)
                return mMorph->getSourceGeometry().get();
            return mSource->asGeometry();
        }

        const Render::Skin* skin() const { return mRig ? &mRig->skin() : nullptr; }

        osg::Matrix sample(const osg::NodePath& path, unsigned frame)
        {
            auto world = osg::computeLocalToWorld(path);
            if (mRig)
                world.preMult(Misc::Convert::toOsg(mRig->pose(mPose, frame)));
            if (mMorph && !mVertices.empty())
                mMorph->evaluate(mVertices);
            return world;
        }
    };

    // The adapter runs on the update thread. Authored processors see their original
    // node paths and frame clocks. Picking and secondary views never tick emitters.
    class FrameExtractor : protected osg::NodeVisitor
    {
        osg::NodeVisitor mClock{ osg::NodeVisitor::CULL_VISITOR, osg::NodeVisitor::TRAVERSE_NONE };
        std::vector<Render::Particle> mParticles;

        void apply(osg::Node& node) override
        {
            if (mClock.getFrameStamp()
                && (dynamic_cast<osgParticle::ParticleProcessor*>(&node)
                    || dynamic_cast<osgParticle::ParticleSystemUpdater*>(&node)))
            {
                mClock.getNodePath() = getNodePath();
                node.traverse(mClock);
                mClock.getNodePath().clear();
            }
            else
                traverse(node);
        }

        void apply(osg::Group& group) override
        {
            if (auto* skeleton = dynamic_cast<Skeleton*>(&group))
                skeleton->markVisible(getTraversalNumber());
            traverse(group);
        }

        void sample(osgParticle::ParticleSystem& source)
        {
            osgParticle::ParticleSystem::ScopedReadLock lock(*source.getReadWriteMutex());
            mParticles.clear();
            const bool fixed = source.getParticleAlignment() == osgParticle::ParticleSystem::FIXED;
            for (int i = 0; i < source.numParticles(); ++i)
            {
                const auto& particle = *source.getParticle(i);
                if (!particle.isAlive())
                    continue;
                const auto& p = particle.getPosition();
                const auto& color = particle.getCurrentColor();
                const auto& angle = particle.getAngle();
                const osg::Quat rotation(angle.x(), osg::X_AXIS, angle.y(), osg::Y_AXIS, angle.z(), osg::Z_AXIS);
                const auto x = rotation * source.getAlignVectorX();
                const auto y = rotation * source.getAlignVectorY();
                mParticles.push_back({ { p.x(), p.y(), p.z(), particle.getCurrentSize() },
                    { color.r(), color.g(), color.b(), color.a() * particle.getCurrentAlpha() },
                    { particle.getSTexCoord(), particle.getTTexCoord(), particle.getSTexTile(),
                        particle.getTTexTile() },
                    { x.x(), x.y(), x.z(), float(fixed) }, { y.x(), y.y(), y.z(), 0.f } });
            }
        }

        void apply(osg::Drawable& drawable) override
        {
            auto* particles = dynamic_cast<osgParticle::ParticleSystem*>(&drawable);
            if (particles)
                sample(*particles);
            emit(drawable, getNodePath(), getTraversalNumber(), particles ? &mParticles : nullptr);
        }

        void apply(osg::Geometry& geometry) override { apply(static_cast<osg::Drawable&>(geometry)); }

    protected:
        FrameExtractor()
            : osg::NodeVisitor(TRAVERSE_ACTIVE_CHILDREN)
        {
        }

        virtual void emit(osg::Drawable& drawable, const osg::NodePath& path, unsigned frame,
            const std::vector<Render::Particle>* particles)
            = 0;

        void extract(
            std::span<const osg::ref_ptr<osg::Group>> roots, unsigned mask, unsigned frame, osg::FrameStamp* clock)
        {
            setTraversalMask(mask);
            setTraversalNumber(frame);
            mClock.setFrameStamp(clock);
            mClock.setTraversalNumber(frame);
            for (const auto& root : roots)
                root->accept(*this);
            mClock.setFrameStamp(nullptr);
        }
    };
}
#endif
