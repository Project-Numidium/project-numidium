#ifndef NUMIDIUM_COMPONENTS_MORPHGEOMETRY_H
#define NUMIDIUM_COMPONENTS_MORPHGEOMETRY_H

#include <components/render/hierarchy.hpp>

#include <osg/Drawable>

namespace SceneUtil
{
    // Per-instance controller weights. Neutral vertices and offsets stay on the shared asset.
    class MorphGeometry : public osg::Drawable
    {
    public:
        MorphGeometry() = default;
        MorphGeometry(const MorphGeometry& copy, const osg::CopyOp& copyop);

        META_Object(SceneUtil, MorphGeometry)

        void setMesh(std::shared_ptr<const Render::Mesh> mesh);
        const std::shared_ptr<const Render::Mesh>& mesh() const { return mMesh; }
        std::span<const float> weights() const { return mWeights; }
        void setWeight(size_t index, float weight);

        using osg::Drawable::accept;
        bool supports(const osg::PrimitiveFunctor&) const override { return true; }
        void accept(osg::PrimitiveFunctor&) const override;
        osg::BoundingBox computeBoundingBox() const override;

    private:
        std::shared_ptr<const Render::Mesh> mMesh;
        std::vector<float> mWeights;
        mutable bool mMorphedBoundingBox = false;
    };
}

#endif
