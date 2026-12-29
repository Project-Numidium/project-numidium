#include "object.hpp"
#include "mtphysics.hpp"
#include <components/misc/rotation.hpp>
#include <components/misc/vector.hpp>
#include <memory>

#include <components/debug/debuglog.hpp>
#include <components/misc/convert.hpp>
#include <components/resource/collisionshapeinstance.hpp>
#include <components/resource/collisionshape.hpp>

namespace MWPhysics
{
    Object::Object(const MWWorld::Ptr& ptr, std::shared_ptr<ObjectShape> shapeInstance, Misc::Rotation rotation,
        int collisionType, PhysicsTaskScheduler* scheduler)
        : CollisionOwner(ptr, Misc::Vec3f())
        , mShapeInstance(std::move(shapeInstance))
        , mSolid(true)
        , mScale(ptr.getCellRef().getScale(), ptr.getCellRef().getScale(), ptr.getCellRef().getScale())
        , mPosition(ptr.getRefData().getPosition().asVec3())
        , mRotation(rotation)
        , mTaskScheduler(scheduler)
        , mCollidedWith(ScriptedCollisionType_None)
    {
        mShapeInstance->setScale(mScale.x());
    }

    Object::~Object()
    {
    }

    Physics::Transform Object::queryTransform() const
    {
        std::lock_guard lock(mPositionMutex);
        return { { mPosition.x(), mPosition.y(), mPosition.z() },
            { static_cast<float>(mRotation.x()), static_cast<float>(mRotation.y()),
                static_cast<float>(mRotation.z()), static_cast<float>(mRotation.w()) } };
    }

    const Resource::CollisionShape& Object::queryGeometry()
    {
        return *mShapeInstance->mGeometry;
    }

    Physics::NavigationInstance Object::navigationInstance() const
    {
        return ObjectShape::navigation(mShapeInstance);
    }

    glm::dmat4 Object::navigationPose() const
    {
        std::lock_guard lock(mPositionMutex);
        return mRotation.pose(mPosition);
    }

    bool Object::hasPhysicalCollision() const
    {
        return mShapeInstance->mGeometry->mVisualCollisionType == Resource::VisualCollisionType::None;
    }

    float Object::lowestPoint() const
    {
        return static_cast<float>(mShapeInstance->bounds(navigationPose()).zMin());
    }

    std::pair<Misc::Vec3f, Misc::Vec3f> Object::doorConnectionPoints(float distance) const
    {
        const auto bounds = mShapeInstance->bounds(glm::dmat4(1.0));
        const auto offset = bounds.xMax() - bounds.xMin() < bounds.yMax() - bounds.yMin() ? Misc::Vec3d(distance, 0, 0)
                                                                                          : Misc::Vec3d(0, distance, 0);
        const auto closed = Misc::Convert::makeRotation(getPtr().getCellRef().getPosition());
        const auto center = bounds.center();
        std::lock_guard lock(mPositionMutex);
        return { closed * (center + offset) + mPosition, closed * (center - offset) + mPosition };
    }

    bool Object::intersectsLocalBounds(const Misc::Vec3f& from, const Misc::Vec3f& to) const
    {
        const auto inverse = glm::inverse(navigationPose());
        const auto bounds = mShapeInstance->bounds(glm::dmat4(1.0));
        const auto start = glm::dvec3(inverse * glm::dvec4(from.x(), from.y(), from.z(), 1));
        const auto delta = glm::dvec3(inverse * glm::dvec4(to.x(), to.y(), to.z(), 1)) - start;
        double enter = 0;
        double leave = 1;
        for (int i = 0; i < 3; ++i)
        {
            const double low = bounds.corner(0)[i] - start[i];
            const double high = bounds.corner(7)[i] - start[i];
            if (delta[i] == 0)
            {
                if (low > 0 || high < 0)
                    return false;
                continue;
            }
            enter = std::max(enter, (delta[i] > 0 ? low : high) / delta[i]);
            leave = std::min(leave, (delta[i] > 0 ? high : low) / delta[i]);
        }
        return enter <= leave;
    }

    void Object::setScale(float scale)
    {
        std::unique_lock<std::mutex> lock(mPositionMutex);
        mScale = { scale, scale, scale };
        mScaleUpdatePending = true;
    }

    void Object::setRotation(Misc::Rotation quat)
    {
        std::unique_lock<std::mutex> lock(mPositionMutex);
        mRotation = quat;
        mTransformUpdatePending = true;
    }

    void Object::updatePosition()
    {
        std::unique_lock<std::mutex> lock(mPositionMutex);
        mPosition = mPtr.getRefData().getPosition().asVec3();
        mTransformUpdatePending = true;
    }

    void Object::commitPositionChange()
    {
        std::unique_lock<std::mutex> lock(mPositionMutex);
        if (mScaleUpdatePending)
        {
            mShapeInstance->setScale(mScale.x());
            mScaleUpdatePending = false;
        }
        if (mTransformUpdatePending)
        {
            mTransformUpdatePending = false;
        }
    }


    bool Object::isSolid() const
    {
        return mSolid;
    }

    void Object::setSolid(bool solid)
    {
        mSolid = solid;
    }

    bool Object::isAnimated() const
    {
        return mShapeInstance->isAnimated();
    }

    bool Object::animateCollisionShapes(const GetNodeTransformRelativeToBase& getNodeTransform)
    {
        if (!isAnimated())
            return false;

        if (!mPtr.getRefData().getBaseNode())
            return false;

        bool result = false;
        for (const auto& [recordIndex, shapeIndex] : mShapeInstance->mGeometry->mAnimatedShapes)
        {
            std::optional<glm::mat4> nodeTransform = getNodeTransform(mPtr, recordIndex);
            if (!nodeTransform)
            {
                Log(Debug::Warning) << "Warning: animateCollisionShapes can't find node " << recordIndex << " for "
                                    << mPtr.getCellRef().getRefId();

                // Remove nonexistent nodes from animated shapes map and early out
                mShapeInstance->forgetNode(recordIndex);
                return false;
            }

            glm::mat4 matrix = *nodeTransform;
            Misc::Vec3f scale;
            for (int axis = 0; axis < 3; ++axis)
            {
                scale[axis] = glm::length(glm::vec3(matrix[axis]));
                if (scale[axis] > 0)
                    matrix[axis] /= scale[axis];
            }
            result |= mShapeInstance->animate(shapeIndex, matrix, scale);
        }
        return result;
    }

    bool Object::collidedWith(ScriptedCollisionType type) const
    {
        return mCollidedWith & type;
    }

    void Object::addCollision(ScriptedCollisionType type)
    {
        std::unique_lock<std::mutex> lock(mPositionMutex);
        mCollidedWith |= type;
    }

    void Object::resetCollisions()
    {
        mCollidedWith = ScriptedCollisionType_None;
    }
}
