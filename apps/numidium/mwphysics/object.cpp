#include "object.hpp"
#include "mtphysics.hpp"
#include <memory>

#include <components/bullethelpers/collisionobject.hpp>
#include <components/debug/debuglog.hpp>
#include <components/misc/convert.hpp>
#include <components/resource/bulletshape.hpp>
#include <components/resource/collisionshape.hpp>
#include <components/physics/backend/bullet/navigation.hpp>
#include <LinearMath/btAabbUtil2.h>

#include <BulletCollision/CollisionShapes/btCompoundShape.h>

#include <LinearMath/btTransform.h>

namespace MWPhysics
{
    Object::Object(const MWWorld::Ptr& ptr, std::shared_ptr<Resource::BulletShapeInstance> shapeInstance,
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
        mCollisionObject = BulletHelpers::makeCollisionObject(mShapeInstance->mCollisionShape.get(),
            Misc::Convert::toBullet(mPosition), Misc::Convert::toBullet(rotation));
        mCollisionObject->setUserPointer(this);
        mShapeInstance->setLocalScaling(mScale);
        mTaskScheduler->addCollisionObject(mCollisionObject.get(), collisionType,
            CollisionType_Actor | CollisionType_HeightMap | CollisionType_Projectile);
    }

    Object::~Object()
    {
        mTaskScheduler->removeCollisionObject(mCollisionObject.get());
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
        if (!mShapeInstance->mGeometry)
            throw std::runtime_error("Missing world query geometry");
        if (!mAnimatedGeometry && isAnimated())
            mAnimatedGeometry = std::make_shared<Resource::CollisionShape>(*mShapeInstance->mGeometry);
        return mAnimatedGeometry ? *mAnimatedGeometry : *mShapeInstance->mGeometry;
    }

    Physics::NavigationInstance Object::navigationInstance() const
    {
        return Physics::Bullet::navigationInstance(mShapeInstance);
    }

    osg::Matrixd Object::navigationPose() const
    {
        return Physics::Bullet::navigationPose(getTransform());
    }

    bool Object::hasPhysicalCollision() const
    {
        return mShapeInstance->mVisualCollisionType == Resource::VisualCollisionType::None;
    }

    float Object::lowestPoint() const
    {
        btVector3 low, high;
        mShapeInstance->mCollisionShape->getAabb(getTransform(), low, high);
        return static_cast<float>(low.z());
    }

    std::pair<osg::Vec3f, osg::Vec3f> Object::doorConnectionPoints(float distance) const
    {
        btVector3 low, high;
        mShapeInstance->mCollisionShape->getAabb(btTransform::getIdentity(), low, high);
        const auto center = (high + low) * 0.5f;
        const auto offset = high.x() - low.x() < high.y() - low.y()
            ? btVector3(distance, 0, 0) : btVector3(0, distance, 0);
        const btTransform closed(
            Misc::Convert::makeBulletQuaternion(getPtr().getCellRef().getPosition()), getTransform().getOrigin());
        return { Misc::Convert::makeOsgVec3f(closed(center + offset)),
            Misc::Convert::makeOsgVec3f(closed(center - offset)) };
    }

    bool Object::intersectsLocalBounds(const osg::Vec3f& from, const osg::Vec3f& to) const
    {
        btVector3 low, high, normal;
        mShapeInstance->mCollisionShape->getAabb(btTransform::getIdentity(), low, high);
        const auto inverse = getTransform().inverse();
        btScalar fraction = 1;
        return btRayAabb(inverse(Misc::Convert::toBullet(from)), inverse(Misc::Convert::toBullet(to)),
            low, high, fraction, normal);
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
            mShapeInstance->setLocalScaling(mScale);
            mScaleUpdatePending = false;
        }
        if (mTransformUpdatePending)
        {
            btTransform trans;
            trans.setOrigin(Misc::Convert::toBullet(mPosition));
            trans.setRotation(Misc::Convert::toBullet(mRotation));
            mCollisionObject->setWorldTransform(trans);
            mTransformUpdatePending = false;
        }
    }

    btTransform Object::getTransform() const
    {
        std::unique_lock<std::mutex> lock(mPositionMutex);
        btTransform trans;
        trans.setOrigin(Misc::Convert::toBullet(mPosition));
        trans.setRotation(Misc::Convert::toBullet(mRotation));
        return trans;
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
        if (mShapeInstance->mAnimatedShapes.empty())
            return false;

        if (!mPtr.getRefData().getBaseNode())
            return false;

        assert(mShapeInstance->mCollisionShape->isCompound());

        btCompoundShape* compound = static_cast<btCompoundShape*>(mShapeInstance->mCollisionShape.get());
        bool result = false;
        for (const auto& [recordIndex, shapeIndex] : mShapeInstance->mAnimatedShapes)
        {
            std::optional<osg::Matrixf> nodeTransform = getNodeTransform(mPtr, recordIndex);
            if (!nodeTransform)
            {
                Log(Debug::Warning) << "Warning: animateCollisionShapes can't find node " << recordIndex << " for "
                                    << mPtr.getCellRef().getRefId();

                // Remove nonexistent nodes from animated shapes map and early out
                mShapeInstance->mAnimatedShapes.erase(recordIndex);
                return false;
            }

            osg::Matrixf matrix = *nodeTransform;
            btVector3 scale = Misc::Convert::toBullet(matrix.getScale());
            matrix.orthoNormalize(matrix);
            if (mAnimatedGeometry)
            {
                auto& child = mAnimatedGeometry->mChildren.at(shapeIndex);
                child.mTransform = matrix;
                child.mScale = nodeTransform->getScale();
            }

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
