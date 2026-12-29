#include "morphgeometry.hpp"

#include <components/sceneutil/editorconvert.hpp>

namespace SceneUtil
{
    MorphGeometry::MorphGeometry(const MorphGeometry& copy, const osg::CopyOp& copyop)
        : osg::Drawable(copy, copyop)
        , mMesh(copy.mMesh)
        , mWeights(copy.mWeights)
    {
    }

    void MorphGeometry::setMesh(std::shared_ptr<const Render::Mesh> mesh)
    {
        mMesh = std::move(mesh);
        mWeights.assign(mMesh->mMorphs.size(), 0.f);
        mMorphedBoundingBox = false;
        dirtyBound();
    }

    void MorphGeometry::setWeight(size_t index, float weight)
    {
        if (index >= mWeights.size() || mWeights[index] == weight)
            return;
        mWeights[index] = weight;
        if (!mMorphedBoundingBox)
            dirtyBound();
    }

    void MorphGeometry::accept(osg::PrimitiveFunctor& func) const
    {
        if (!mMesh)
            return;
        Render::Deformation streams;
        streams.morph(*mMesh, mWeights);
        std::vector<osg::Vec3f> vertices;
        for (const auto& point : streams.mPositions.empty() ? mMesh->mPositions : streams.mPositions)
            vertices.push_back(Misc::Convert::toOsg(point));
        func.setVertexArray(static_cast<unsigned>(vertices.size()), vertices.data());
        func.drawElements(GL_TRIANGLES, static_cast<GLsizei>(mMesh->mIndices.size()), mMesh->mIndices.data());
    }

    osg::BoundingBox MorphGeometry::computeBoundingBox() const
    {
        osg::BoundingBox box;
        if (!mMesh)
            return box;
        // Before animation starts, placement needs the original bounds. Afterwards include every offset.
        for (size_t i = 1; i < mWeights.size(); ++i)
            mMorphedBoundingBox |= mWeights[i] != 0.f;
        if (!mMorphedBoundingBox)
        {
            for (const auto& point : mMesh->mPositions)
                box.expandBy(Misc::Convert::toOsg(point));
            return box;
        }
        const auto& targets = mMesh->mMorphs;
        for (size_t i = 0; i < targets.front().size(); ++i)
        {
            auto low = targets.front()[i];
            auto high = low;
            for (size_t j = 1; j < targets.size(); ++j)
            {
                if (i >= targets[j].size())
                    continue;
                low += glm::min(targets[j][i], glm::vec3(0.f));
                high += glm::max(targets[j][i], glm::vec3(0.f));
            }
            box.expandBy(Misc::Convert::toOsg(low));
            box.expandBy(Misc::Convert::toOsg(high));
        }
        return box;
    }
}
