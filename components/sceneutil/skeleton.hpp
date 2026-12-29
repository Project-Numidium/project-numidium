#ifndef NUMIDIUM_COMPONENTS_NIFOSG_SKELETON_H
#define NUMIDIUM_COMPONENTS_NIFOSG_SKELETON_H

#include "actorbindings.hpp"
#include <osg/Group>

#include <cstdint>

namespace SceneUtil
{

    // Adapter for legacy transform controllers. Joint resolution and poses live in Render.
    class Skeleton : public osg::Group
    {
    public:
        Skeleton();
        Skeleton(const Skeleton& copy, const osg::CopyOp& copyop);

        META_Node(SceneUtil, Skeleton)

        std::uint64_t revision();
        void setBindings(std::weak_ptr<ActorBindings> bindings);
        size_t bind(std::string_view name);
        const glm::mat4* matrix(size_t index) const { return mPose.matrix(index); }

        /// Request an update of bone matrices. May be a no-op if already updated in this frame.
        void updateBoneMatrices(unsigned int traversalNumber);

        enum ActiveType
        {
            Inactive = 0,
            SemiActive, /// Like Active, but don't bother with Update (including new bounding box) if we're off-screen
            Active
        };

        /// Set the skinning active flag. Inactive skeletons will not have their child rigs updated.
        /// You should set this flag to false if you know that bones are not currently moving.
        void setActive(ActiveType active);

        bool getActive() const;
        bool shouldUpdate(unsigned frame) const;
        void markVisible(unsigned int frame) { mLastCullFrameNumber = frame; }

        void traverse(osg::NodeVisitor& nv) override;

        void markDirty();

        void childInserted(unsigned int) override;
        void childRemoved(unsigned int, unsigned int) override;

    private:
        std::weak_ptr<ActorBindings> mBindings;
        JointBindings mJoints;
        Render::RigPose mPose;
        std::uint64_t mRevision = 1;
        std::uint64_t mSceneRevision = 0;
        bool mDirty = true;

        ActiveType mActive;

        unsigned int mLastFrameNumber;
        unsigned int mLastCullFrameNumber;
    };

}

#endif
