#include "havokcollision.hpp"

#include <components/misc/convert.hpp>

#include <components/nif/collisionloader.hpp>

#include "data.hpp"
#include "parent.hpp"
#include "physics.hpp"
#include "triangles.hpp"

#include <components/resource/collisionshape.hpp>

#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <utility>

namespace Nif
{
    namespace
    {
        // Early Bethesda streams store rigid-body lengths in Havok units. NiTriStripsData
        // and the scene graph already use model units. Placement scale is applied by the scene.
        constexpr float units = 7.f;

        bool solid(const HavokFilter& filter)
        {
            // Legacy bhk layer numbers. Phantoms are excluded separately by body type.
            switch (filter.mLayer)
            {
                case 11: // Water
                case 12: // Trigger
                case 15: // Non-collidable
                case 16: // Cloud trap
                case 18: // Portal
                case 21: // Avoid box
                    return false;
                default:
                    return true;
            }
        }

        struct Builder
        {
            Resource::CollisionShape& mResult;
            int mNode;

            [[noreturn]] void fail(const std::string& reason) const
            {
                throw std::runtime_error("Invalid authored collision in " + std::string(mResult.mFileName.value())
                    + " at node " + std::to_string(mNode) + ": " + reason);
            }

            void add(Resource::CollisionChild::Shape shape, glm::mat4 transform, unsigned material)
            {
                const auto scale = extractCollisionScale(transform);
                if (!(scale.x() > 0 && scale.y() > 0 && scale.z() > 0)
                    || !std::isfinite(scale.length2()) || !std::isfinite(glm::dot(transform[3], transform[3])))
                    fail("invalid transform");
                mResult.mChildren.push_back({ std::move(shape), transform, scale, mNode, material });
            }

            void strips(const bhkNiTriStripsShape& shape, const glm::mat4& transform)
            {
                const auto basis = glm::scale(transform, glm::vec3(shape.mScale));
                for (std::size_t i = 0; i < shape.mData.size(); ++i)
                {
                    if (i < shape.mHavokFilters.size() && !solid(shape.mHavokFilters[i]))
                        continue;
                    if (shape.mData[i].empty())
                        fail("missing triangle strips");
                    const auto& data = shape.mData[i].get();
                    auto mesh = std::make_shared<Physics::TriangleMesh>();
                    mesh->mVertices = data.mVertices;
                    for (const auto& vertex : mesh->mVertices)
                        if (!std::isfinite(vertex.length2()))
                            fail("invalid triangle vertex");
                    stripsToTriangleMesh(*mesh, data.mStrips);
                    if (mesh->mTriangles.empty())
                        fail("empty triangle strips");
                    for (const auto& triangle : mesh->mTriangles)
                        if (std::ranges::max(triangle) >= mesh->mVertices.size())
                            fail("triangle index out of range");
                    add(std::move(mesh), basis, shape.mHavokMaterial.mMaterial);
                }
            }

            void append(const bhkShapePtr& link, const glm::mat4& transform, unsigned depth = 0)
            {
                if (link.empty() || depth > 64)
                    fail("missing or cyclic shape link");
                const auto* shape = link.getPtr();
                if (const auto* tree = dynamic_cast<const bhkBvTreeShape*>(shape))
                {
                    // Jolt builds its own acceleration structure from the linked geometry.
                    append(tree->mShape, transform, depth + 1);
                }
                else if (const auto* mesh = dynamic_cast<const bhkNiTriStripsShape*>(shape))
                    strips(*mesh, transform);
                else if (const auto* list = dynamic_cast<const bhkListShape*>(shape))
                {
                    for (std::size_t i = 0; i < list->mSubshapes.size(); ++i)
                        if (i >= list->mHavokFilters.size() || solid(list->mHavokFilters[i]))
                            append(list->mSubshapes[i], transform, depth + 1);
                }
                else if (const auto* child = dynamic_cast<const bhkConvexTransformShape*>(shape))
                {
                    auto local = child->mTransform;
                    local[3] = glm::vec4(glm::vec3(local[3]) * units, 1.f);
                    append(child->mShape, transform * local, depth + 1);
                }
                else if (const auto* vertices = dynamic_cast<const bhkConvexVerticesShape*>(shape))
                {
                    Resource::ConvexHull hull;
                    for (const auto& vertex : vertices->mVertices)
                    {
                        const auto point = glm::vec3(vertex) * units;
                        if (!std::isfinite(glm::dot(point, point)))
                            fail("invalid hull vertex");
                        hull.mVertices.push_back(point);
                    }
                    if (hull.mVertices.size() < 4)
                        fail("incomplete convex hull");
                    add(std::move(hull), transform, vertices->mHavokMaterial.mMaterial);
                }
                else if (const auto* box = dynamic_cast<const bhkBoxShape*>(shape))
                {
                    const auto half = box->mExtents * units;
                    if (!(half.x > 0 && half.y > 0 && half.z > 0))
                        fail("invalid box");
                    add(Physics::Box{ { half.x, half.y, half.z } }, transform, box->mHavokMaterial.mMaterial);
                }
                else if (const auto* capsule = dynamic_cast<const bhkCapsuleShape*>(shape))
                {
                    const auto axis = capsule->mPoint2 - capsule->mPoint1;
                    const auto center = (capsule->mPoint1 + capsule->mPoint2) * (units / 2);
                    const float radius = capsule->mRadius * units;
                    if (!(radius > 0))
                        fail("invalid capsule radius");
                    const auto pose = glm::translate(transform, center);
                    if (glm::dot(axis, axis) == 0)
                        add(Physics::Sphere{ radius }, pose, capsule->mHavokMaterial.mMaterial);
                    else
                    {
                        const glm::quat rotation(glm::vec3(0, 0, 1), glm::normalize(axis));
                        add(Physics::Capsule{ radius, glm::length(axis) * units + 2 * radius },
                            pose * glm::mat4_cast(rotation), capsule->mHavokMaterial.mMaterial);
                    }
                }
                else if (shape->mRecordType == RC_bhkSphereShape)
                {
                    const auto& sphere = static_cast<const bhkSphereShape&>(*shape);
                    if (!(sphere.mRadius > 0))
                        fail("invalid sphere radius");
                    add(Physics::Sphere{ sphere.mRadius * units }, transform, sphere.mHavokMaterial.mMaterial);
                }
                else
                    fail("unsupported shape " + shape->mRecordName);
            }
        };
    }

    // Keep non-solid sensing geometry separate from movement and interaction casts.
    void appendHavokTrigger(const NiAVObject& node, Resource::CollisionShape& result)
    {
        const auto* collision = dynamic_cast<const bhkCollisionObject*>(node.mCollision.getPtr());
        if (!collision || collision->mBody.empty())
            return;
        const auto* body = dynamic_cast<const bhkWorldObject*>(collision->mBody.getPtr());
        if (!body || body->mShape.empty())
            return;
        auto transform = node.mTransform.matrix();
        auto* current = &node;
        for (int depth = 0; !current->mParents.empty(); ++depth)
        {
            if (depth >= 128)
                throw std::runtime_error("Cyclic trigger node hierarchy");
            current = current->mParents.front();
            transform = current->mTransform.matrix() * transform;
        }
        if (const auto* phantom = dynamic_cast<const bhkSimpleShapePhantom*>(body))
        {
            auto local = phantom->mTransform;
            local[3] = glm::vec4(glm::vec3(local[3]) * units, 1.f);
            transform *= local;
        }
        else if (body->mHavokFilter.mLayer != 12)
            return;
        else if (body->mRecordType == RC_bhkRigidBodyT)
        {
            const auto& info = static_cast<const bhkRigidBody&>(*body).mInfo;
            auto local = glm::mat4_cast(glm::quat(glm::normalize(info.mRotation)));
            local[3] = glm::vec4(glm::vec3(info.mTranslation) * units, 1.f);
            transform *= local;
        }
        Builder{ result, static_cast<int>(node.mRecordIndex) }.append(body->mShape, transform);
    }

    void appendHavokCollision(const NiAVObject& node, const Parent* parent, Resource::CollisionShape& result)
    {
        const auto* collision = dynamic_cast<const bhkCollisionObject*>(node.mCollision.getPtr());
        if (!collision || collision->mBody.empty())
            return;
        const auto* body = dynamic_cast<const bhkRigidBody*>(collision->mBody.getPtr());
        if (!body || !solid(body->mHavokFilter)
            || body->bhkEntity::mInfo.mResponseType == HkResponseType::Response_None)
            return;

        glm::mat4 transform = node.mTransform.matrix();
        for (; parent; parent = parent->mParent)
            transform = parent->mNiNode.mTransform.matrix() * transform;

        // Only the transformed body subtype has a local offset. Plain rigid bodies
        // often retain unrelated exporter coordinates in these fields.
        if (body->mRecordType == RC_bhkRigidBodyT)
        {
            auto local = glm::mat4_cast(glm::quat(glm::normalize(body->mInfo.mRotation)));
            local[3] = glm::vec4(glm::vec3(body->mInfo.mTranslation) * units, 1.f);
            transform *= local;
        }
        const auto first = result.mChildren.size();
        Builder{ result, static_cast<int>(node.mRecordIndex) }.append(body->mShape, transform);
        if (first == result.mChildren.size())
            return;

        const auto& info = body->mInfo;
        using Motion = HkMotionType;
        const bool movable
            = (info.mMotionType >= Motion::Motion_Dynamic && info.mMotionType <= Motion::Motion_BoxStabilized)
            || info.mMotionType == Motion::Motion_ThinBox;
        result.mParts.push_back({ body->mRecordIndex, node.mRecordIndex, body->mHavokFilter.mLayer, movable, info.mMass,
            info.mFriction, info.mRestitution, info.mLinearDamping, info.mAngularDamping, transform });

        for (const auto& link : body->mConstraints)
        {
            // TES4 wraps knee and elbow hinges in a malleable constraint. The outer
            // constraint owns the resolved endpoints. Lock both swing axes and
            // retain the authored hinge limits around the twist axis.
            if (const auto* wrap = dynamic_cast<const bhkMalleableConstraint*>(link.getPtr());
                wrap && wrap->mConstraint.mType == HkConstraintType::LimitedHinge
                && !wrap->mInfo.mEntityA.empty() && !wrap->mInfo.mEntityB.empty())
            {
                const auto& hinge = wrap->mConstraint.mLimitedHingeInfo;
                const auto end = [](const auto& entity, const auto& frame) {
                    return Resource::SwingJoint::End{ entity->mRecordIndex, glm::vec3(frame.mPivot) * units,
                        glm::vec3(frame.mAxis), glm::vec3(frame.mPerpAxis2) };
                };
                result.mJoints.push_back({ end(wrap->mInfo.mEntityA, hinge.mDataA),
                    end(wrap->mInfo.mEntityB, hinge.mDataB), 0, 0, 0, hinge.mMinAngle, hinge.mMaxAngle,
                    hinge.mMaxFriction * units * units });
                continue;
            }
            const auto* joint = dynamic_cast<const bhkRagdollConstraint*>(link.getPtr());
            if (!joint || joint->mInfo.mEntityA.empty() || joint->mInfo.mEntityB.empty())
            {
                result.mUnsupportedJoint = true;
                continue;
            }
            const auto& c = joint->mConstraint;
            const auto end = [](const auto& entity, const auto& frame) {
                return Resource::SwingJoint::End{ entity->mRecordIndex, glm::vec3(frame.mPivot) * units,
                    glm::vec3(frame.mTwist), glm::vec3(frame.mPlane) };
            };
            result.mJoints.push_back({ end(joint->mInfo.mEntityA, c.mDataA), end(joint->mInfo.mEntityB, c.mDataB),
                c.mConeMaxAngle, c.mPlaneMinAngle, c.mPlaneMaxAngle, c.mTwistMinAngle, c.mTwistMaxAngle,
                c.mMaxFriction * units * units });
        }
    }
}
