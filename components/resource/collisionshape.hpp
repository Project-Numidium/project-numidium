#ifndef NUMIDIUM_COMPONENTS_RESOURCE_COLLISIONSHAPE_HPP
#define NUMIDIUM_COMPONENTS_RESOURCE_COLLISIONSHAPE_HPP

#include <components/misc/vector.hpp>
#include <components/physics/scenequery.hpp>
#include <components/physics/trianglemesh.hpp>
#include <components/vfs/pathutil.hpp>

#include <glm/mat4x4.hpp>

#include <map>
#include <memory>
#include <optional>
#include <string>
#include <variant>
#include <vector>

namespace Resource
{
    struct CollisionBox
    {
        Misc::Vec3f mExtents;
        Misc::Vec3f mCenter;
    };

    enum class VisualCollisionType
    {
        None,
        Default,
        Camera
    };

    struct ConvexHull
    {
        std::vector<glm::vec3> mVertices;
    };

    struct Heightfield
    {
        std::uint32_t mColumns;
        std::uint32_t mRows;
        float mSpacing;
        std::vector<float> mHeights;
        bool mAlternatingDiagonals;

        Physics::TriangleMesh triangulate() const;
    };

    struct CollisionChild
    {
        using Shape = std::variant<Physics::Box, Physics::Sphere, Physics::Capsule, Physics::Cylinder,
            std::shared_ptr<const Physics::TriangleMesh>, ConvexHull, Heightfield>;

        Shape mShape;
        // Keep the full normalized basis including reflections. A quaternion would lose negative winding.
        glm::mat4 mTransform{ 1.f };
        Misc::Vec3f mScale{ 1, 1, 1 };
        int mRecordIndex = -1;
        std::uint32_t mMaterial = 0;
        Physics::Layer mLayer = Physics::Layer::World;
    };

    struct RigidPart
    {
        unsigned mBody;
        unsigned mNode;
        unsigned char mLayer;
        bool mMovable;
        float mMass;
        float mFriction;
        float mRestitution;
        float mLinearDamping;
        float mAngularDamping;
        glm::mat4 mFrame{ 1.f };
    };

    struct SwingJoint
    {
        struct End
        {
            unsigned mBody;
            glm::vec3 mPivot, mTwist, mPlane;
        };
        End mA, mB;
        float mCone, mPlaneMin, mPlaneMax, mTwistMin, mTwistMax, mFriction;
    };

    // Each list is a compound in source traversal order. Animation indexes address solid children only.
    struct CollisionShape
    {
        // A procedural primitive or terrain may have a direct root. NIF roots retain compound semantics.
        std::optional<CollisionChild::Shape> mRoot;
        std::vector<CollisionChild> mChildren;
        std::vector<CollisionChild> mAvoid;
        CollisionBox mCollisionBox;
        std::map<int, int> mAnimatedShapes;
        VFS::Path::Normalized mFileName;
        std::string mFileHash;
        VisualCollisionType mVisualCollisionType = VisualCollisionType::None;

        std::vector<RigidPart> mParts;
        std::vector<SwingJoint> mJoints;
        bool mUnsupportedJoint = false;

        bool hasCollision() const { return mRoot || !mChildren.empty(); }
    };
}
#endif
