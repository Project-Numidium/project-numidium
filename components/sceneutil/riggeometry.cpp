#include "riggeometry.hpp"

#include <osg/MatrixTransform>

#include <components/debug/debuglog.hpp>
#include <components/misc/strings/algorithm.hpp>
#include <components/sceneutil/editorconvert.hpp>

#include "skeleton.hpp"
#include "util.hpp"

namespace SceneUtil
{

    RigGeometry::RigGeometry()
    {
        setNumChildrenRequiringUpdateTraversal(1);
        // update done in accept(NodeVisitor&)
    }

    RigGeometry::RigGeometry(const RigGeometry& copy, const osg::CopyOp& copyop)
        : Drawable(copy, copyop)
        , mMesh(copy.mMesh)
    {
        setNumChildrenRequiringUpdateTraversal(1);
    }

    void RigGeometry::setMesh(std::shared_ptr<const Render::Mesh> mesh)
    {
        if (!mesh || !mesh->mSkin)
            throw std::invalid_argument("Missing mesh skin");
        mMesh = std::move(mesh);
        mRevision = 0;
    }

    void RigGeometry::bindSkin() const
    {
        if (mRevision == mSkeleton->revision())
            return;
        mJoints.clear();
        for (const Render::Skin::Bone& info : mMesh->mSkin->mBones)
        {
            mJoints.push_back(mSkeleton->bind(info.mName));
            if (mJoints.back() == Render::NoParent)
                Log(Debug::Error) << "Error: RigGeometry did not find bone " << info.mName;
        }
        mRevision = mSkeleton->revision();
    }

    glm::mat4 RigGeometry::pose(std::span<glm::mat4> palette, unsigned int frame) const
    {
        if (!mSkeleton.valid() || !mMesh || palette.size() != mMesh->mSkin->mBones.size())
            return glm::mat4(1.f);
        bindSkin();
        mPoseFrame = frame;
        mSkeleton->updateBoneMatrices(frame);
        mMesh->mSkin->palette(palette, [&](size_t index) { return mSkeleton->matrix(mJoints[index]); });
        return mMesh->mSkin->mTransform * mSkinToSkeleton;
    }

    void RigGeometry::updateBounds(osg::NodeVisitor* nv)
    {
        // Equipment can move to another skeleton, including one with the same revision number.
        const auto& path = nv->getNodePath();
        size_t first = path.size() - 1;
        Skeleton* skeleton = nullptr;
        while (first > 0)
        {
            auto* parent = path[first - 1];
            if (!parent->asTransform() && (skeleton = dynamic_cast<Skeleton*>(parent)))
                break;
            --first;
        }
        if (!skeleton || !mMesh)
            return;
        if (mSkeleton.get() != skeleton)
        {
            mSkeleton = skeleton;
            mRevision = 0;
            mBoundsFirstFrame = true;
        }
        if (!skeleton->getActive() && !mBoundsFirstFrame && mRevision == skeleton->revision())
            return;
        mBoundsFirstFrame = false;

        bindSkin();
        mPoseFrame = nv->getTraversalNumber();
        mSkeleton->updateBoneMatrices(mPoseFrame);

        updateSkinToSkelMatrix(std::span(path).subspan(first, path.size() - first - 1));

        osg::BoundingBox box;
        const auto transform = mMesh->mSkin->mTransform * mSkinToSkeleton;

        size_t index = 0;
        for (const Render::Skin::Bone& info : mMesh->mSkin->mBones)
        {
            const auto* bone = mSkeleton->matrix(mJoints[index++]);
            if (bone == nullptr)
                continue;

            const auto& center = info.mBoundSphere.mCenter;
            osg::BoundingSpheref bs(osg::Vec3f(center.x, center.y, center.z), info.mBoundSphere.mRadius);
            transformBoundingSphere(Misc::Convert::toOsg(transform * *bone), bs);
            box.expandBy(bs);
        }

        if (box != _boundingBox)
        {
            _boundingBox = box;
            _boundingSphere = osg::BoundingSphere(_boundingBox);
            _boundingSphereComputed = true;
            for (unsigned int i = 0; i < getNumParents(); ++i)
                getParent(i)->dirtyBound();
        }
    }

    void RigGeometry::updateSkinToSkelMatrix(std::span<osg::Node* const> path)
    {
        mSkinToSkeleton = glm::mat4(1.f);
        if (path.empty())
            return;
        auto end = path.end();
        const auto& name = mMesh->mSkin->mRootBone;
        if (!name.empty())
            end = std::find_if(path.begin(), path.end(),
                [&](const auto* node) { return Misc::StringUtils::ciEqual(node->getName(), name); });
        if (end != path.end())
            ++end;
        else if (path.back()->getName() == getName())
            --end; // Keep the shape's own transform when the authored root is absent.
        glm::dmat4 local(1.);
        for (auto it = path.begin(); it != end; ++it)
        {
            if (const auto* transform = (*it)->asTransform())
            {
                osg::Matrixd matrix;
                transform->computeLocalToWorldMatrix(matrix, nullptr);
                if (transform->getReferenceFrame() != osg::Transform::RELATIVE_RF)
                    local = glm::dmat4(1.);
                local *= Misc::Convert::toGlmDouble(matrix);
            }
        }
        // A zero scale can be authored to hide a part. Never publish a singular inverse.
        if (local != glm::dmat4(1.) && glm::determinant(local) != 0.)
            mSkinToSkeleton = glm::mat4(glm::inverse(local));
    }

    void RigGeometry::accept(osg::NodeVisitor& nv)
    {
        if (!nv.validNodeMask(*this))
            return;

        nv.pushOntoNodePath(this);

        if (nv.getVisitorType() == osg::NodeVisitor::UPDATE_VISITOR)
            updateBounds(&nv);
        else
            nv.apply(*this);

        nv.popFromNodePath();
    }

    void RigGeometry::accept(osg::PrimitiveFunctor& func) const
    {
        // Legacy CPU queries only need positions. Never allocate render geometry or graphics buffers.
        if (!mMesh)
            return;
        const auto& source = mMesh->mPositions;
        std::vector<osg::Vec3f> vertices;
        vertices.reserve(source.size());
        for (const auto& point : source)
            vertices.push_back(Misc::Convert::toOsg(point));
        if (mSkeleton.valid())
        {
            std::vector<glm::mat4> palette(mMesh->mSkin->mBones.size());
            const auto transform = pose(palette, mPoseFrame);
            mMesh->mSkin->deform(palette, [&](auto vertex, const glm::mat4& matrix) {
                const glm::vec4 point(source.at(vertex), 1.f);
                vertices[vertex] = Misc::Convert::toOsg(glm::vec3(transform * matrix * point));
            });
        }
        func.setVertexArray(static_cast<unsigned>(vertices.size()), vertices.data());
        func.drawElements(GL_TRIANGLES, static_cast<GLsizei>(mMesh->mIndices.size()), mMesh->mIndices.data());
    }
}
