#include "bulletnifloader.hpp"

#include <components/misc/convert.hpp>
#include <components/nif/collisionloader.hpp>

#include <BulletCollision/CollisionShapes/btBoxShape.h>
#include <BulletCollision/CollisionShapes/btCapsuleShape.h>
#include <BulletCollision/CollisionShapes/btCompoundShape.h>
#include <BulletCollision/CollisionShapes/btConvexHullShape.h>
#include <BulletCollision/CollisionShapes/btCylinderShape.h>
#include <BulletCollision/CollisionShapes/btSphereShape.h>
#include <BulletCollision/CollisionShapes/btTriangleMesh.h>

namespace NifBullet
{
    namespace
    {
        Resource::CollisionShapePtr buildMesh(const Physics::TriangleMesh& source)
        {
            if (source.mVertices.empty() || source.mTriangles.empty())
                throw std::invalid_argument("Empty collision mesh");
            auto mesh = std::make_unique<btTriangleMesh>();
            mesh->preallocateVertices(static_cast<int>(source.mVertices.size()));
            mesh->preallocateIndices(static_cast<int>(source.mTriangles.size() * 3));
            for (const auto& vertex : source.mVertices)
                mesh->findOrAddVertex(Misc::Convert::toBullet(vertex), false);
            for (const auto& triangle : source.mTriangles)
            {
                for (auto index : triangle)
                    if (index >= source.mVertices.size())
                        throw std::invalid_argument("Collision triangle outside vertex array");
                mesh->addTriangleIndices(triangle[0], triangle[1], triangle[2]);
            }
            Resource::CollisionShapePtr result(new Resource::TriangleMeshShape(mesh.get(), true));
            mesh.release();
            return result;
        }

        Resource::CollisionShapePtr buildPrimitive(const Resource::CollisionChild::Shape& primitive)
        {
            using namespace Physics;
            using Ptr = Resource::CollisionShapePtr;
            return std::visit([](const auto& value) -> Ptr {
                using T = std::decay_t<decltype(value)>;
                if constexpr (std::is_same_v<T, Box>)
                {
                    const auto& half = value.mHalfExtents;
                    return Ptr(new btBoxShape({ half.mX, half.mY, half.mZ }));
                }
                else if constexpr (std::is_same_v<T, Sphere>)
                    return Ptr(new btSphereShape(value.mRadius));
                else if constexpr (std::is_same_v<T, Capsule>)
                    return Ptr(new btCapsuleShapeZ(value.mRadius, value.mHeight - 2 * value.mRadius));
                else if constexpr (std::is_same_v<T, Cylinder>)
                    return Ptr(new btCylinderShapeZ({ value.mRadius, value.mRadius, value.mHeight / 2 }));
                else if constexpr (std::is_same_v<T, Resource::ConvexHull>)
                {
                    auto hull = std::make_unique<btConvexHullShape>();
                    for (const auto& vertex : value.mVertices)
                        hull->addPoint(Misc::Convert::toBullet(vertex), false);
                    hull->recalcLocalAabb();
                    return Ptr(hull.release());
                }
                else if constexpr (std::is_same_v<T, Resource::Heightfield>)
                    return buildMesh(value.triangulate());
                else
                {
                    if (!value)
                        throw std::invalid_argument("Missing collision mesh");
                    return buildMesh(*value);
                }
            }, primitive);
        }

        Resource::CollisionShapePtr buildCompound(const std::vector<Resource::CollisionChild>& children)
        {
            if (children.empty())
                return {};
            std::unique_ptr<btCompoundShape, Resource::DeleteCollisionShape> compound(new btCompoundShape);
            for (const auto& child : children)
            {
                auto scaled = buildPrimitive(child.mShape);
                const auto scale = Misc::Convert::toBullet(child.mScale);
                if (scaled->getShapeType() == TRIANGLE_MESH_SHAPE_PROXYTYPE)
                {
                    auto* base = static_cast<btBvhTriangleMeshShape*>(scaled.get());
                    auto* wrapper = new Resource::ScaledTriangleMeshShape(base, scale);
                    scaled.release();
                    scaled.reset(wrapper);
                }
                else
                    scaled->setLocalScaling(scale);

                btTransform trans;
                trans.setOrigin(Misc::Convert::toBullet(child.mTransform.getTrans()));
                for (int i = 0; i < 3; ++i)
                    for (int j = 0; j < 3; ++j)
                        trans.getBasis()[i][j] = child.mTransform(j, i);
                compound->addChildShape(trans, scaled.get());
                scaled.release();
            }
            return compound;
        }
    }

    std::shared_ptr<Resource::BulletShape> buildShape(std::shared_ptr<const Resource::CollisionShape> source)
    {
        if (!source)
            return {};
        auto shape = std::make_shared<Resource::BulletShape>();
        shape->mCollisionShape = source->mRoot ? buildPrimitive(*source->mRoot) : buildCompound(source->mChildren);
        shape->mAvoidCollisionShape = buildCompound(source->mAvoid);
        shape->mCollisionBox = source->mCollisionBox;
        shape->mAnimatedShapes = source->mAnimatedShapes;
        shape->mFileName = source->mFileName;
        shape->mFileHash = source->mFileHash;
        shape->mVisualCollisionType = source->mVisualCollisionType;
        shape->mGeometry = std::move(source);
        return shape;
    }

    std::shared_ptr<Resource::BulletShape> BulletNifLoader::load(Nif::FileView nif)
    {
        return buildShape(Nif::CollisionLoader().load(nif));
    }

    std::shared_ptr<Resource::BulletShape> BulletNifLoader::loadInteractionMesh(Nif::FileView nif)
    {
        return buildShape(Nif::CollisionLoader().loadInteractionMesh(nif));
    }

    std::shared_ptr<Resource::BulletShape> BulletNifLoader::loadVisualMesh(Nif::FileView nif)
    {
        return buildShape(Nif::CollisionLoader().loadVisualMesh(nif));
    }
}
