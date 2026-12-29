#ifndef NUMIDIUM_COMPONENTS_NIFOSG_SKELETON_H
#define NUMIDIUM_COMPONENTS_NIFOSG_SKELETON_H

#include <components/render/rig.hpp>
#include <osg/Group>
#include <osg/MatrixTransform>

#include <cstdint>

namespace SceneUtil
{

    struct SkeletonJoints
    {
        Render::Rig mRig;
        std::vector<osg::MatrixTransform*> mSources;
    };

    using NodeMap = std::unordered_map<std::string, osg::ref_ptr<osg::MatrixTransform>, Misc::StringUtils::CiHash,
        Misc::StringUtils::CiEqual>;

    NodeMap mapJoints(const SkeletonJoints& bindings);
    void stripSkin(osg::Node& root);
    void removeDrawables(osg::Node& root, std::string_view prefix);
    SkeletonJoints indexJoints(osg::Node& root, bool bonesOnly = false);
    osg::Group* findGroup(osg::Node& root, std::string_view name);
    const osg::Group* findGroup(const osg::Node& root, std::string_view name);
    std::vector<const osg::Node*> selectSkins(const osg::Node& root, std::string_view filter);

    // Adapter for legacy transform controllers. Joint resolution and poses live in Render.
    class Skeleton : public osg::Group
    {
    public:
        Skeleton();
        Skeleton(const Skeleton& copy, const osg::CopyOp& copyop);

        META_Node(SceneUtil, Skeleton)

        std::uint64_t revision();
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
        SkeletonJoints mJoints;
        Render::RigPose mPose;
        std::uint64_t mRevision = 1;
        bool mDirty = true;

        ActiveType mActive;

        unsigned int mLastFrameNumber;
        unsigned int mLastCullFrameNumber;
    };

}

#endif
