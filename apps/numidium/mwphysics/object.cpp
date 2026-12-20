#include "object.hpp"
#include "mtphysics.hpp"
#include <memory>

#ifndef NUMIDIUM_JOLT_ONLY
#include <components/bullethelpers/collisionobject.hpp>
#endif
#include <components/debug/debuglog.hpp>
#include <components/misc/convert.hpp>
#ifdef NUMIDIUM_JOLT_ONLY
#include <components/resource/collisionshapeinstance.hpp>
#else
#include <components/resource/bulletshape.hpp>
#endif
#include <components/resource/collisionshape.hpp>
#ifndef NUMIDIUM_JOLT_ONLY
#include <components/physics/backend/bullet/navigation.hpp>
#include <LinearMath/btAabbUtil2.h>

#include <BulletCollision/CollisionShapes/btCompoundShape.h>

#include <LinearMath/btTransform.h>
#endif

namespace MWPhysics
{
    Object::Object(const MWWorld::Ptr& ptr, std::shared_ptr<ObjectShape> shapeInstance,
        osg::Quat rotation, int collisionType, PhysicsTaskScheduler* scheduler)
        : CollisionOwner(ptr, osg::Vec3f())
        , mShapeInstance(std::move(shapeInstance))
        , mSolid(true)
        , mScale(ptr.getCellRef().getScale(), ptr.getCellRef().getScale(), ptr.getCellRef().getScale())
        , mPosition(ptr.getRefData().getPosition().asVec3())
        , mRotation(rotation)
        , mTaskScheduler(scheduler)
        , mCollidedWith(ScriptedCollisionType_None)
    {
#ifdef NUMIDIUM_JOLT_ONLY
        mShapeInstance->setScale(mScale.x());
#else
        mCollisionObject = BulletHelpers::makeCollisionObject(mShapeInstance->mCollisionShape.get(),
            Misc::Convert::toBullet(mPosition), Misc::Convert::toBullet(rotation));
        mCollisionObject->setUserPointer(this);
        mShapeInstance->setLocalScaling(mScale);
        mTaskScheduler->addCollisionObject(mCollisionObject.get(), collisionType,
            CollisionType_Actor | CollisionType_HeightMap | CollisionType_Projectile);
#endif
    }

    Object::~Object()
    {
#ifndef NUMIDIUM_JOLT_ONLY
        mTaskScheduler->removeCollisionObject(mCollisionObject.get());
#endif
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
#ifdef NUMIDIUM_JOLT_ONLY
        return *mShapeInstance->mGeometry;
#else
        if (!mShapeInstance->mGeometry)
            throw std::runtime_error("Missing world query geometry");
        if (!mAnimatedGeometry && isAnimated())
            mAnimatedGeometry = std::make_shared<Resource::CollisionShape>(*mShapeInstance->mGeometry);
        return mAnimatedGeometry ? *mAnimatedGeometry : *mShapeInstance->mGeometry;
#endif
    }

    Physics::NavigationInstance Object::navigationInstance() const
    {
#ifdef NUMIDIUM_JOLT_ONLY
        return ObjectShape::navigation(mShapeInstance);
#else
        return Physics::Bullet::navigationInstance(mShapeInstance);
#endif
    }

    osg::Matrixd Object::navigationPose() const
    {
#ifdef NUMIDIUM_JOLT_ONLY
        std::lock_guard lock(mPositionMutex);
        return osg::Matrixd::rotate(mRotation) * osg::Matrixd::translate(mPosition);
#else
        return Physics::Bullet::navigationPose(getTransform());
#endif
    }

    bool Object::hasPhysicalCollision() const
    {
#ifdef NUMIDIUM_JOLT_ONLY
        return mShapeInstance->mGeometry->mVisualCollisionType == Resource::VisualCollisionType::None;
#else
        return mShapeInstance->mVisualCollisionType == Resource::VisualCollisionType::None;
#endif
    }

    float Object::lowestPoint() const
    {
#ifdef NUMIDIUM_JOLT_ONLY
        return static_cast<float>(mShapeInstance->bounds(navigationPose()).zMin());
#else
        btVector3 low, high;
        mShapeInstance->mCollisionShape->getAabb(getTransform(), low, high);
        return static_cast<float>(low.z());
#endif
    }

    std::pair<osg::Vec3f, osg::Vec3f> Object::doorConnectionPoints(float distance) const
    {
#ifdef NUMIDIUM_JOLT_ONLY
        const auto bounds = mShapeInstance->bounds(osg::Matrixd::identity());
        const auto offset = bounds.xMax() - bounds.xMin() < bounds.yMax() - bounds.yMin()
            ? osg::Vec3d(distance, 0, 0) : osg::Vec3d(0, distance, 0);
        const auto closed = osg::Matrixd::rotate(Misc::Convert::makeOsgQuat(getPtr().getCellRef().getPosition()))
            * osg::Matrixd::translate(navigationPose().getTrans());
        return { (bounds.center() + offset) * closed, (bounds.center() - offset) * closed };
#else
        btVector3 low, high;
        mShapeInstance->mCollisionShape->getAabb(btTransform::getIdentity(), low, high);
        const auto center = (high + low) * 0.5f;
        const auto offset = high.x() - low.x() < high.y() - low.y()
            ? btVector3(distance, 0, 0) : btVector3(0, distance, 0);
        const btTransform closed(
            Misc::Convert::makeBulletQuaternion(getPtr().getCellRef().getPosition()), getTransform().getOrigin());
        return { Misc::Convert::makeOsgVec3f(closed(center + offset)),
            Misc::Convert::makeOsgVec3f(closed(center - offset)) };
#endif
    }

    bool Object::intersectsLocalBounds(const osg::Vec3f& from, const osg::Vec3f& to) const
    {
#ifdef NUMIDIUM_JOLT_ONLY
        const auto inverse = osg::Matrixd::inverse(navigationPose());
        const auto bounds = mShapeInstance->bounds(osg::Matrixd::identity());
        const auto start = osg::Vec3d(from) * inverse;
        const auto delta = osg::Vec3d(to) * inverse - start;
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
#else
        btVector3 low, high, normal;
        mShapeInstance->mCollisionShape->getAabb(btTransform::getIdentity(), low, high);
        const auto inverse = getTransform().inverse();
        btScalar fraction = 1;
        return btRayAabb(inverse(Misc::Convert::toBullet(from)), inverse(Misc::Convert::toBullet(to)),
            low, high, fraction, normal);
#endif
    }

    void Object::setScale(float scale)
    {
        std::unique_lock<std::mutex> lock(mPositionMutex);
        mScale = { scale, scale, scale };
        mScaleUpdatePending = true;
    }

    void Object::setRotation(osg::Quat quat)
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
#ifdef NUMIDIUM_JOLT_ONLY
            mShapeInstance->setScale(mScale.x());
#else
            mShapeInstance->setLocalScaling(mScale);
#endif
            mScaleUpdatePending = false;
        }
        if (mTransformUpdatePending)
        {
#ifndef NUMIDIUM_JOLT_ONLY
            btTransform trans;
            trans.setOrigin(Misc::Convert::toBullet(mPosition));
            trans.setRotation(Misc::Convert::toBullet(mRotation));
            mCollisionObject->setWorldTransform(trans);
#endif
            mTransformUpdatePending = false;
        }
    }

#ifndef NUMIDIUM_JOLT_ONLY
    btTransform Object::getTransform() const
    {
        std::unique_lock<std::mutex> lock(mPositionMutex);
        btTransform trans;
        trans.setOrigin(Misc::Convert::toBullet(mPosition));
        trans.setRotation(Misc::Convert::toBullet(mRotation));
        return trans;
    }
#endif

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

#ifndef NUMIDIUM_JOLT_ONLY
        assert(mShapeInstance->mCollisionShape->isCompound());

        btCompoundShape* compound = static_cast<btCompoundShape*>(mShapeInstance->mCollisionShape.get());
#endif
        bool result = false;
#ifdef NUMIDIUM_JOLT_ONLY
        for (const auto& [recordIndex, shapeIndex] : mShapeInstance->mGeometry->mAnimatedShapes)
#else
        for (const auto& [recordIndex, shapeIndex] : mShapeInstance->mAnimatedShapes)
#endif
        {
            std::optional<osg::Matrixf> nodeTransform = getNodeTransform(mPtr, recordIndex);
            if (!nodeTransform)
            {
                Log(Debug::Warning) << "Warning: animateCollisionShapes can't find node " << recordIndex << " for "
                                    << mPtr.getCellRef().getRefId();

                // Remove nonexistent nodes from animated shapes map and early out
#ifdef NUMIDIUM_JOLT_ONLY
                mShapeInstance->forgetNode(recordIndex);
#else
                mShapeInstance->mAnimatedShapes.erase(recordIndex);
#endif
                return false;
            }

            osg::Matrixf matrix = *nodeTransform;
#ifndef NUMIDIUM_JOLT_ONLY
            btVector3 scale = Misc::Convert::toBullet(matrix.getScale());
#endif
            matrix.orthoNormalize(matrix);
#ifdef NUMIDIUM_JOLT_ONLY
            result |= mShapeInstance->animate(shapeIndex, matrix, nodeTransform->getScale());
#else
            if (mAnimatedGeometry)
            {
                auto& child = mAnimatedGeometry->mChildren.at(shapeIndex);
                child.mTransform = matrix;
                child.mScale = nodeTransform->getScale();
            }
#endif

#ifndef NUMIDIUM_JOLT_ONLY
            btTransform transform;
            transform.setOrigin(Misc::Convert::toBullet(matrix.getTrans()) * compound->getLocalScaling());
            for (int i = 0; i < 3; ++i)
                for (int j = 0; j < 3; ++j)
                    transform.getBasis()[i][j] = matrix(j, i); // NB column/row major difference

            btCollisionShape* childShape = compound->getChildShape(shapeIndex);
            btVector3 newScale = compound->getLocalScaling() * scale;

            if (childShape->getLocalScaling() != newScale)
            {
                childShape->setLocalScaling(newScale);
                result = true;
            }

            if (!(transform == compound->getChildTransform(shapeIndex)))
            {
                compound->updateChildTransform(shapeIndex, transform);
                result = true;
            }
#endif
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
