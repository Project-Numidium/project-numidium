#include "shape.hpp"
#include <components/misc/vector.hpp>

#include <components/misc/convert.hpp>

#include <Jolt/Physics/Collision/Shape/BoxShape.h>
#include <Jolt/Physics/Collision/Shape/CapsuleShape.h>
#include <Jolt/Physics/Collision/Shape/ConvexHullShape.h>
#include <Jolt/Physics/Collision/Shape/CylinderShape.h>
#include <Jolt/Physics/Collision/Shape/MeshShape.h>
#include <Jolt/Physics/Collision/Shape/RotatedTranslatedShape.h>
#include <Jolt/Physics/Collision/Shape/SphereShape.h>
#include <Jolt/Physics/Collision/Shape/StaticCompoundShape.h>

#include <algorithm>
#include <list>
#include <map>
#include <mutex>
#include <stdexcept>

namespace Physics::Jolt
{
    namespace
    {
        JPH::Vec3 vector(const Misc::Vec3f& v)
        {
            return { v.x(), v.y(), v.z() };
        }

        JPH::ShapeRefC checked(const JPH::Shape::ShapeResult& result)
        {
            if (result.HasError())
                throw std::invalid_argument(result.GetError().c_str());
            return result.Get();
        }

        JPH::ShapeRefC mesh(const TriangleMesh& source, const Resource::CollisionChild* child)
        {
            JPH::VertexList vertices;
            for (auto vertex : source.mVertices)
            {
                // Bake the signed basis into vertices. Reflections cannot be encoded by a rotation.
                if (child)
                    vertex = Misc::Convert::fromGlm(glm::vec3(child->mTransform
                        * glm::vec4(Misc::Convert::toGlm(Misc::componentMultiply(vertex, child->mScale)), 1.f)));
                vertices.emplace_back(vertex.x(), vertex.y(), vertex.z());
            }
            JPH::IndexedTriangleList triangles;
            for (const auto& t : source.mTriangles)
            {
                if (std::max({ t[0], t[1], t[2] }) >= vertices.size())
                    throw std::invalid_argument("Invalid Jolt triangle index");
                triangles.emplace_back(t[0], t[1], t[2], 0);
            }
            return checked(JPH::MeshShapeSettings(std::move(vertices), std::move(triangles)).Create());
        }

        // Instances of one immutable NIF mesh share the cooked acceleration structure.
        // Signed child transforms are baked into the triangles and must match exactly.
        JPH::ShapeRefC cooked(const std::shared_ptr<const TriangleMesh>& source, const Resource::CollisionChild* child)
        {
            struct Entry
            {
                std::weak_ptr<const TriangleMesh> mOwner;
                glm::mat4 mMatrix;
                Misc::Vec3f mScale;
                JPH::ShapeRefC mShape;
                std::list<const TriangleMesh*>::iterator mPosition;
            };
            static std::mutex mutex;
            static std::list<const TriangleMesh*> recent;
            static std::map<const TriangleMesh*, Entry> cache;
            const auto matrix = child ? child->mTransform : glm::mat4(1.f);
            const auto scale = child ? child->mScale : Misc::Vec3f(1, 1, 1);
            {
                std::lock_guard lock(mutex);
                if (auto it = cache.find(source.get()); it != cache.end())
                {
                    const auto& entry = it->second;
                    if (!entry.mOwner.expired() && entry.mMatrix == matrix && entry.mScale == scale)
                    {
                        recent.splice(recent.begin(), recent, entry.mPosition);
                        return entry.mShape;
                    }
                }
            }
            auto shape = mesh(*source, child);
            // A cache miss can race a preload. Replace a stale address or another
            // transform without freeing large batches of Jolt shapes on the calling thread.
            decltype(cache)::node_type retired;
            std::lock_guard lock(mutex);
            if (auto it = cache.find(source.get()); it != cache.end())
            {
                recent.erase(it->second.mPosition);
                retired = cache.extract(it);
            }
            else if (cache.size() >= 2048)
            {
                retired = cache.extract(recent.back());
                recent.pop_back();
            }
            recent.push_front(source.get());
            cache.emplace(source.get(), Entry{ source, matrix, scale, shape, recent.begin() });
            return shape;
        }

        JPH::ShapeRefC upright(const JPH::ShapeRefC& shape)
        {
            const auto rotation = JPH::Quat::sRotation(JPH::Vec3::sAxisX(), JPH::JPH_PI / 2);
            return new JPH::RotatedTranslatedShape(JPH::Vec3::sZero(), rotation, shape);
        }

        JPH::ShapeRefC primitive(const Resource::CollisionChild::Shape& shape)
        {
            return std::visit([](const auto& value) -> JPH::ShapeRefC {
                using T = std::decay_t<decltype(value)>;
                if constexpr (std::is_same_v<T, Box>)
                {
                    const auto p = value.mHalfExtents;
                    return checked(JPH::BoxShapeSettings({ p.mX, p.mY, p.mZ },
                        std::min({ 0.04f, p.mX / 2, p.mY / 2, p.mZ / 2 })).Create());
                }
                else if constexpr (std::is_same_v<T, Sphere>)
                    return checked(JPH::SphereShapeSettings(value.mRadius).Create());
                else if constexpr (std::is_same_v<T, Cylinder>)
                    return upright(checked(JPH::CylinderShapeSettings(value.mHeight / 2, value.mRadius,
                        cylinderConvexRadius(value.mRadius, value.mHeight)).Create()));
                else if constexpr (std::is_same_v<T, Capsule>)
                    return upright(checked(JPH::CapsuleShapeSettings(value.mHeight / 2 - value.mRadius,
                        value.mRadius).Create()));
                else if constexpr (std::is_same_v<T, Resource::ConvexHull>)
                {
                    JPH::Array<JPH::Vec3> points;
                    for (const auto& v : value.mVertices)
                        points.emplace_back(v.x, v.y, v.z);
                    return checked(JPH::ConvexHullShapeSettings(points).Create());
                }
                else if constexpr (std::is_same_v<T, Resource::Heightfield>)
                    return mesh(value.triangulate(), nullptr);
                else
                {
                    if (!value)
                        throw std::invalid_argument("Missing Jolt collision mesh");
                    return cooked(value, nullptr);
                }
            }, shape);
        }
    }

    JPH::ShapeRefC buildShape(const Resource::CollisionShape& source)
    {
        if (source.mRoot)
            return primitive(*source.mRoot);

        JPH::StaticCompoundShapeSettings compound;
        for (const auto& child : source.mChildren)
        {
            if (const auto* indexed = std::get_if<std::shared_ptr<const TriangleMesh>>(&child.mShape); indexed && *indexed)
            {
                compound.AddShape(JPH::Vec3::sZero(), JPH::Quat::sIdentity(), cooked(*indexed, &child));
                continue;
            }
            const auto shape = checked(primitive(child.mShape)->ScaleShape(vector(child.mScale)));
            const auto q = glm::quat_cast(child.mTransform);
            const JPH::Quat rotation(q.x, q.y, q.z, q.w);
            compound.AddShape(
                vector(Misc::Convert::fromGlm(glm::vec3(child.mTransform[3]))), rotation.Normalized(), shape);
        }
        return checked(compound.Create());
    }

    float cylinderConvexRadius(float radius, float height)
    {
        return std::min({ 0.04f, height / 4, radius / 2 });
    }

    JPH::ShapeRefC queryHull(const Query& query)
    {
        if (query.mCylinder)
            return checked(JPH::CylinderShapeSettings(query.mHeight / 2, query.mRadius,
                cylinderConvexRadius(query.mRadius, query.mHeight)).Create());
        if (query.mHeight > 2 * query.mRadius)
            return checked(JPH::CapsuleShapeSettings(query.mHeight / 2 - query.mRadius, query.mRadius).Create());
        return primitive(Sphere{ query.mRadius });
    }
}
