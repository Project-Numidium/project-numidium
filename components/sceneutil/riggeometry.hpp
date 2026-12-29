#ifndef NUMIDIUM_COMPONENTS_NIFOSG_RIGGEOMETRY_H
#define NUMIDIUM_COMPONENTS_NIFOSG_RIGGEOMETRY_H

#include <components/render/hierarchy.hpp>
#include <osg/Drawable>
#include <osg/observer_ptr>

#include <memory>
#include <string_view>

namespace SceneUtil
{
    class Skeleton;

    // Simulation handle for a skinned mesh. Vulkan consumes the immutable source and a per-instance palette.
    class RigGeometry : public osg::Drawable
    {
    public:
        RigGeometry();
        RigGeometry(const RigGeometry& copy, const osg::CopyOp& copyop);

        META_Object(SceneUtil, RigGeometry)

        void setMesh(std::shared_ptr<const Render::Mesh> mesh);
        const std::shared_ptr<const Render::Mesh>& mesh() const { return mMesh; }
        glm::mat4 pose(std::span<glm::mat4> palette, unsigned int frame) const;

        void accept(osg::NodeVisitor& nv) override;
        bool supports(const osg::PrimitiveFunctor&) const override { return true; }
        void accept(osg::PrimitiveFunctor&) const override;

    private:
        void updateBounds(osg::NodeVisitor* nv);
        void bindSkin() const;
        mutable unsigned int mPoseFrame = 0;
        mutable std::uint64_t mRevision = 0;
        mutable std::vector<size_t> mJoints;
        std::shared_ptr<const Render::Mesh> mMesh;
        osg::observer_ptr<Skeleton> mSkeleton;
        glm::mat4 mSkinToSkeleton{ 1.f };
        bool mBoundsFirstFrame{ true };

        void updateSkinToSkelMatrix(std::span<osg::Node* const> path);
    };

}

#endif
