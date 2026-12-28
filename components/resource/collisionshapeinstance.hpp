#ifndef NUMIDIUM_RESOURCE_COLLISIONSHAPEINSTANCE_HPP
#define NUMIDIUM_RESOURCE_COLLISIONSHAPEINSTANCE_HPP

#include <components/misc/convert.hpp>

#include <components/physics/navigation.hpp>

#include <algorithm>
#include <stdexcept>

namespace Resource
{
    // A placement owns the animation state. Indexed mesh data stays in the content cache.
    class CollisionShapeInstance
    {
        std::shared_ptr<CollisionShape> mAnimated;
        osg::BoundingBoxd mSolidBounds;
        osg::BoundingBoxd mAvoidBounds;

        static osg::BoundingBoxd transform(const osg::BoundingBoxd& box, const glm::dmat4& pose)
        {
            osg::BoundingBoxd result;
            for (unsigned int i = 0; i < 8; ++i)
            {
                const glm::dvec4 corner(Misc::Convert::toGlmDouble(box.corner(i)), 1.0);
                result.expandBy(Misc::Convert::toOsg(glm::dvec3(pose * corner)));
            }
            return result;
        }

        static osg::BoundingBoxd meshBounds(const CollisionChild::Shape& shape)
        {
            // Both NIF children and the scene-graph fallback use indexed meshes.
            const auto& mesh = *std::get<std::shared_ptr<const Physics::TriangleMesh>>(shape);
            osg::BoundingBoxd box;
            for (const auto& v : mesh.mVertices)
                box.expandBy(osg::Vec3d(v));
            return box;
        }

        static osg::BoundingBoxd compoundBounds(const std::vector<CollisionChild>& children)
        {
            osg::BoundingBoxd result;
            for (const auto& child : children)
                result.expandBy(transform(meshBounds(child.mShape),
                    glm::scale(glm::dmat4(child.mTransform), glm::dvec3(Misc::Convert::toGlm(child.mScale)))));
            return result;
        }

        Physics::NavigationShape::Parts parts(bool avoid) const
        {
            Physics::NavigationShape::Parts result{ { glm::dmat4(1.0), osg::Vec3d(mScale, mScale, mScale) } };
            for (const auto& child : avoid ? mGeometry->mAvoid : mGeometry->mChildren)
            {
                glm::dmat4 pose(child.mTransform);
                pose[3] = glm::dvec4(glm::dvec3(pose[3]) * double(mScale), 1.0);
                result.push_back({ pose, osg::Vec3d(child.mScale) * mScale });
            }
            return result;
        }

        double mScale = 1;

    public:
        explicit CollisionShapeInstance(std::shared_ptr<const CollisionShape> source)
            : mGeometry(std::move(source))
        {
            if (!mGeometry->mAnimatedShapes.empty())
            {
                mAnimated = std::make_shared<CollisionShape>(*mGeometry);
                mGeometry = mAnimated;
            }
            mSolidBounds = localBounds(*mGeometry);
            mAvoidBounds = compoundBounds(mGeometry->mAvoid);
        }

        std::shared_ptr<const CollisionShape> mGeometry;

        static osg::BoundingBoxd localBounds(const CollisionShape& shape)
        {
            return shape.mRoot ? meshBounds(*shape.mRoot) : compoundBounds(shape.mChildren);
        }

        bool isAnimated() const { return !mGeometry->mAnimatedShapes.empty(); }

        void forgetNode(int record) { mAnimated->mAnimatedShapes.erase(record); }

        bool animate(int index, const osg::Matrixf& matrix, const osg::Vec3f& scale)
        {
            auto& child = mAnimated->mChildren.at(index);
            if (child.mTransform == Misc::Convert::toGlm(matrix) && child.mScale == scale)
                return false;
            child.mTransform = Misc::Convert::toGlm(matrix);
            child.mScale = scale;
            mSolidBounds = localBounds(*mGeometry);
            return true;
        }

        void setScale(double scale) { mScale = scale; }

        osg::BoundingBoxd bounds(const glm::dmat4& pose, bool avoid = false) const
        {
            return transform(avoid ? mAvoidBounds : mSolidBounds, glm::scale(pose, glm::dvec3(mScale)));
        }

        static Physics::NavigationInstance navigation(const std::shared_ptr<CollisionShapeInstance>& instance)
        {
            const auto make = [&](bool avoid) {
                Physics::NavigationShape result;
                result.mSource = instance->mGeometry;
                result.mAvoid = avoid;
                result.mIdentity = avoid ? &instance->mAvoidBounds : &instance->mSolidBounds;
                result.mBounds = [instance, avoid](const glm::dmat4& pose) { return instance->bounds(pose, avoid); };
                result.mParts = [instance, avoid] { return instance->parts(avoid); };
                return result;
            };
            Physics::NavigationInstance result;
            result.mSolid = make(false);
            if (!instance->mGeometry->mAvoid.empty())
                result.mAvoid = make(true);
            return result;
        }
    };
}

#endif
