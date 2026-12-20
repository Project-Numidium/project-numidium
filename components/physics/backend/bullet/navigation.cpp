#include "navigation.hpp"

#include <components/physics/navigationloader.hpp>
#include <components/resource/bulletshapemanager.hpp>

#include <components/bullethelpers/processtrianglecallback.hpp>
#include <components/bullethelpers/transformboundingbox.hpp>
#include <components/misc/convert.hpp>

#include <BulletCollision/CollisionShapes/btBoxShape.h>
#include <BulletCollision/CollisionShapes/btCompoundShape.h>
#include <BulletCollision/CollisionShapes/btHeightfieldTerrainShape.h>
#include <LinearMath/btAabbUtil2.h>

#include <stdexcept>

namespace Physics
{
    NavigationLoader makeNavigationLoader(const VFS::Manager& vfs, Resource::SceneManager& sceneManager,
        Resource::NifFileManager& nifFileManager, double expiryDelay)
    {
        auto cache = std::make_shared<Resource::BulletShapeManager>(&vfs, &sceneManager, &nifFileManager, expiryDelay);
        return [cache](VFS::Path::NormalizedView path, const ESM::Position& position, float scale) -> NavigationObject {
            auto shape = cache->getShape(path);
            if (!shape || !shape->mCollisionShape || shape->mVisualCollisionType != Resource::VisualCollisionType::None)
                return {};

            auto instance = std::make_shared<Resource::BulletShapeInstance>(std::move(shape));
            instance->setLocalScaling(btVector3(scale, scale, scale));
            const btTransform transform(Misc::Convert::toBullet(Misc::Convert::makeOsgQuat(position)),
                Misc::Convert::toBullet(position.asVec3()));
            return { Bullet::navigationInstance(instance), Bullet::navigationPose(transform) };
        };
    }
}

namespace Physics::Bullet
{
    osg::Matrixd navigationPose(const btTransform& transform)
    {
        osg::Matrixd result;
        for (int i = 0; i < 3; ++i)
        {
            result(3, i) = transform.getOrigin()[i];
            for (int j = 0; j < 3; ++j)
                result(j, i) = transform.getBasis()[i][j];
        }
        return result;
    }

    namespace
    {
        btTransform nativePose(const osg::Matrixd& pose)
        {
            btTransform result;
            for (int i = 0; i < 3; ++i)
            {
                result.getOrigin()[i] = pose(3, i);
                for (int j = 0; j < 3; ++j)
                    result.getBasis()[i][j] = pose(j, i);
            }
            return result;
        }

        osg::Vec3d vector(const btVector3& v)
        {
            return { v.x(), v.y(), v.z() };
        }

        void parts(const btCollisionShape& shape, const btTransform& pose, NavigationShape::Parts& result)
        {
            result.push_back({ navigationPose(pose), vector(shape.getLocalScaling()) });
            if (shape.isCompound())
            {
                const auto& compound = static_cast<const btCompoundShape&>(shape);
                for (int i = 0; i < compound.getNumChildShapes(); ++i)
                    parts(*compound.getChildShape(i), compound.getChildTransform(i), result);
            }
        }

        // Legacy shapes used by procedural objects, non-NIF content and native comparison fixtures.
        void triangles(const btCollisionShape& shape, const btTransform& transform, osg::Vec2f low,
            osg::Vec2f high, const NavigationShape::Emit& emit)
        {
            if (shape.isCompound())
            {
                const auto& compound = static_cast<const btCompoundShape&>(shape);
                for (int i = 0; i < compound.getNumChildShapes(); ++i)
                    triangles(*compound.getChildShape(i), transform * compound.getChildTransform(i), low, high, emit);
                return;
            }
            if (shape.getShapeType() == BOX_SHAPE_PROXYTYPE)
            {
                constexpr std::array<int, 36> indices{ {
                    0, 2, 3, // triangle 0
                    3, 1, 0, // triangle 1
                    0, 4, 6, // triangle 2
                    6, 2, 0, // triangle 3
                    0, 1, 5, // triangle 4
                    5, 4, 0, // triangle 5
                    7, 5, 1, // triangle 6
                    1, 3, 7, // triangle 7
                    7, 3, 2, // triangle 8
                    2, 6, 7, // triangle 9
                    7, 6, 4, // triangle 10
                    4, 5, 7, // triangle 11
                } };
                const auto& box = static_cast<const btBoxShape&>(shape);
                for (std::size_t i = 0; i < indices.size(); i += 3)
                {
                    NavigationShape::Triangle vertices;
                    for (std::size_t j = 0; j < 3; ++j)
                    {
                        btVector3 position;
                        box.getVertex(indices[i + j], position);
                        vertices[j] = Misc::Convert::toOsg(transform(position));
                    }
                    emit(vertices);
                }
                return;
            }
            if (!shape.isConcave())
                throw std::invalid_argument("Unsupported navigation geometry");
            const bool terrain = shape.getShapeType() == TERRAIN_SHAPE_PROXYTYPE;
            btVector3 aabbMin, aabbMax;
            shape.getAabb(btTransform::getIdentity(), aabbMin, aabbMax);
            if (terrain)
            {
                BulletHelpers::transformBoundingBox(transform, aabbMin, aabbMax);

                aabbMin.setX(std::max(static_cast<btScalar>(low.x()), aabbMin.x()));
                aabbMin.setX(std::min(static_cast<btScalar>(high.x()), aabbMin.x()));
                aabbMin.setY(std::max(static_cast<btScalar>(low.y()), aabbMin.y()));
                aabbMin.setY(std::min(static_cast<btScalar>(high.y()), aabbMin.y()));

                aabbMax.setX(std::max(static_cast<btScalar>(low.x()), aabbMax.x()));
                aabbMax.setX(std::min(static_cast<btScalar>(high.x()), aabbMax.x()));
                aabbMax.setY(std::max(static_cast<btScalar>(low.y()), aabbMax.y()));
                aabbMax.setY(std::min(static_cast<btScalar>(high.y()), aabbMax.y()));

                BulletHelpers::transformBoundingBox(transform.inverse(), aabbMin, aabbMax);
            }
            const auto limit = std::numeric_limits<btScalar>::max() * std::numeric_limits<btScalar>::epsilon();
            const btVector3 boundsMin(low.x(), low.y(), -limit);
            const btVector3 boundsMax(high.x(), high.y(), limit);
            auto callback = BulletHelpers::makeProcessTriangleCallback([&](btVector3* triangle, int, int) {
                std::array<btVector3, 3> points;
                for (std::size_t i = 0; i < 3; ++i)
                    points[i] = transform(triangle[i]);
                if (!terrain && !TestTriangleAgainstAabb2(points.data(), boundsMin, boundsMax))
                    return;
                if (!terrain)
                    std::reverse(points.begin(), points.end());
                emit({ Misc::Convert::toOsg(points[0]), Misc::Convert::toOsg(points[1]), Misc::Convert::toOsg(points[2]) });
            });
            static_cast<const btConcaveShape&>(shape).processAllTriangles(&callback, aabbMin, aabbMax);
        }
    }

    NavigationShape navigationShape(
        std::shared_ptr<const Resource::BulletShapeInstance> instance, const btCollisionShape& shape)
    {
        NavigationShape result;
        result.mIdentity = &shape;
        if (instance)
        {
            result.mSource = instance->mGeometry;
            result.mAvoid = instance->mAvoidCollisionShape.get() == &shape;
            if (!result.mSource)
            {
                auto metadata = std::make_shared<Resource::CollisionShape>();
                metadata->mFileName = instance->mFileName;
                metadata->mFileHash = instance->mFileHash;
                result.mSource = std::move(metadata);
            }
            if (const auto& root = result.mSource->mRoot; root && std::holds_alternative<Resource::Heightfield>(*root))
                result.mTerrain = std::make_shared<const TriangleMesh>(std::get<Resource::Heightfield>(*root).triangulate());
        }
        // Keep the native instance alive for all operations on this view.
        result.mBounds = [owner = std::move(instance), &shape](const osg::Matrixd& pose) {
            btVector3 low, high;
            shape.getAabb(nativePose(pose), low, high);
            return osg::BoundingBoxd(vector(low), vector(high));
        };
        result.mParts = [&shape] {
            NavigationShape::Parts state;
            parts(shape, btTransform::getIdentity(), state);
            return state;
        };
        result.mTriangles = [&shape](const osg::Matrixd& pose, osg::Vec2f low, osg::Vec2f high,
                                const NavigationShape::Emit& emit) {
            triangles(shape, nativePose(pose), low, high, emit);
        };
        return result;
    }

    NavigationInstance navigationInstance(const std::shared_ptr<const Resource::BulletShapeInstance>& instance)
    {
        NavigationInstance result;
        result.mSolid = navigationShape(instance, *instance->mCollisionShape);
        if (instance->mAvoidCollisionShape)
            result.mAvoid = navigationShape(instance, *instance->mAvoidCollisionShape);
        return result;
    }
}
