#include "geometry.hpp"
#include <components/misc/bounds.hpp>
#include <components/misc/convert.hpp>
#include <components/misc/vector.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <numbers>

#include <components/misc/convert.hpp>

#include "operators.hpp"
#include <memory>

#include <components/detournavigator/recastmesh.hpp>
#include <components/detournavigator/recastmeshbuilder.hpp>

#include <DetourCommon.h>

#include <gmock/gmock.h>
#include <gtest/gtest.h>

#include <array>

namespace DetourNavigator
{
    static inline bool operator==(const Water& lhs, const Water& rhs)
    {
        const auto tie = [](const Water& v) { return std::tie(v.mCellSize, v.mLevel); };
        return tie(lhs) == tie(rhs);
    }

    static inline bool operator==(const CellWater& lhs, const CellWater& rhs)
    {
        const auto tie = [](const CellWater& v) { return std::tie(v.mCellPosition, v.mWater); };
        return tie(lhs) == tie(rhs);
    }

    static inline bool operator==(const Heightfield& lhs, const Heightfield& rhs)
    {
        return makeTuple(lhs) == makeTuple(rhs);
    }

    static inline bool operator==(const FlatHeightfield& lhs, const FlatHeightfield& rhs)
    {
        const auto tie = [](const FlatHeightfield& v) { return std::tie(v.mCellPosition, v.mCellSize, v.mHeight); };
        return tie(lhs) == tie(rhs);
    }
}

namespace
{
    using namespace testing;
    using namespace DetourNavigator;
    using namespace DetourNavigator::Tests;

    struct DetourNavigatorRecastMeshBuilderTest : Test
    {
        TileBounds mBounds;
        const Version mVersion{ 0, 0 };
        const ObjectTransform mObjectTransform{ ESM::Position{ { 0, 0, 0 }, { 0, 0, 0 } }, 0.0f };

        DetourNavigatorRecastMeshBuilderTest()
        {
            mBounds.mMin = Misc::Vec2f(-std::numeric_limits<float>::max() * std::numeric_limits<float>::epsilon(),
                -std::numeric_limits<float>::max() * std::numeric_limits<float>::epsilon());
            mBounds.mMax = Misc::Vec2f(std::numeric_limits<float>::max() * std::numeric_limits<float>::epsilon(),
                std::numeric_limits<float>::max() * std::numeric_limits<float>::epsilon());
        }
    };

    TEST_F(DetourNavigatorRecastMeshBuilderTest, indexed_source_matches_native_before_and_after_animation)
    {
        auto mesh = std::make_shared<Physics::TriangleMesh>();
        mesh->mVertices = { { -1, -1, 0 }, { 1, -1, 0 }, { 1, 1, 0 }, { -1, 1, 0 } };
        mesh->mTriangles = { { 0, 1, 2 }, { 0, 2, 3 } };
        auto source = std::make_shared<Resource::CollisionShape>();
        source->mChildren.push_back({ mesh, glm::translate(glm::mat4(1), glm::vec3(1, 2, 3)), { 2, 3, 1 }, 17 });
        source->mAnimatedShapes.emplace(17, 0);
        source->mAvoid.push_back({ mesh, glm::scale(glm::mat4(1), glm::vec3(-1, 1, 1)), { 1, 2, 1 }, 18 });
        const auto instance = std::make_shared<Resource::CollisionShapeInstance>(source);
        instance->setScale(2);
        const auto shapes = Resource::CollisionShapeInstance::navigation(instance);
        const auto transform = glm::translate(glm::dmat4(1), glm::dvec3(7, -3, 5))
            * glm::rotate(glm::dmat4(1), 0.7, glm::dvec3(0, 0, 1));
        const auto compare = [&](const Physics::NavigationShape& view, AreaType area) {
            auto native = view;
            native.mSource.reset();
            native.mTriangles = [&](const glm::dmat4& transform, Misc::Vec2f low, Misc::Vec2f high,
                                    const Physics::NavigationShape::Emit& emit) {
                const auto& child = (view.mAvoid ? instance->mGeometry->mAvoid : instance->mGeometry->mChildren).at(0);
                for (const auto& face : mesh->mTriangles)
                {
                    Physics::NavigationShape::Triangle triangle;
                    Misc::Boundsd bounds;
                    for (int i = 0; i < 3; ++i)
                    {
                        const auto v = mesh->mVertices[face[i]];
                        const Misc::Vec3d scaled(
                            v.x() * child.mScale.x(), v.y() * child.mScale.y(), v.z() * child.mScale.z());
                        const glm::dvec3 local = glm::dmat4(child.mTransform) * glm::dvec4(scaled.mValue, 1.);
                        const Misc::Vec3d point(glm::dvec3(transform * glm::dvec4(local * 2., 1.)));
                        triangle[2 - i] = point;
                        bounds.expandBy(point);
                    }
                    if (bounds.xMax() >= low.x() && bounds.yMax() >= low.y() && bounds.xMin() <= high.x()
                        && bounds.yMin() <= high.y())
                        emit(triangle);
                }
            };
            RecastMeshBuilder before(mBounds);
            RecastMeshBuilder after(mBounds);
            before.addObject(native, transform, area, mObjectTransform);
            after.addObject(view, transform, area, mObjectTransform);
            const auto expected = std::move(before).create(mVersion);
            const auto actual = std::move(after).create(mVersion);
            EXPECT_EQ(expected->getMesh().getVertices(), actual->getMesh().getVertices());
            EXPECT_EQ(expected->getMesh().getIndices(), actual->getMesh().getIndices());
            EXPECT_EQ(expected->getMesh().getAreaTypes(), actual->getMesh().getAreaTypes());
            ASSERT_EQ(actual->getMeshSources().size(), 1u);
            EXPECT_EQ(actual->getMeshSources().front().mShape.get(), instance->mGeometry.get());
        };
        compare(shapes.mSolid, AreaType_ground);
        compare(shapes.mAvoid, AreaType_null);
        instance->animate(0,
            glm::translate(glm::mat4(1), glm::vec3(5, 0, 7)) * glm::rotate(glm::mat4(1), 0.5f, glm::vec3(1, 0, 0)),
            { 2, 3, 1 });
        compare(shapes.mSolid, AreaType_ground);
        mBounds = { { 1000, 1000 }, { 1010, 1010 } };
        compare(shapes.mSolid, AreaType_ground);
    }

    TEST_F(DetourNavigatorRecastMeshBuilderTest, create_for_empty_should_return_empty)
    {
        RecastMeshBuilder builder(mBounds);
        const auto recastMesh = std::move(builder).create(mVersion);
        EXPECT_EQ(recastMesh->getMesh().getVertices(), std::vector<float>());
        EXPECT_EQ(recastMesh->getMesh().getIndices(), std::vector<int>());
        EXPECT_EQ(recastMesh->getMesh().getAreaTypes(), std::vector<AreaType>());
    }

    TEST_F(DetourNavigatorRecastMeshBuilderTest, add_bhv_triangle_mesh_shape)
    {
        TestMesh mesh;
        mesh.addTriangle(Misc::Vec3f(-1, -1, 0), Misc::Vec3f(-1, 1, 0), Misc::Vec3f(1, -1, 0));
        GeometryFixture shape(mesh);

        RecastMeshBuilder builder(mBounds);
        builder.addObject(shape.view(), (glm::dmat4(1.)), AreaType_ground, mObjectTransform);
        const auto recastMesh = std::move(builder).create(mVersion);
        EXPECT_EQ(recastMesh->getMesh().getVertices(),
            std::vector<float>({
                -1,
                -1,
                0, // vertex 0
                -1,
                1,
                0, // vertex 1
                1,
                -1,
                0, // vertex 2
            }))
            << recastMesh->getMesh().getVertices();
        EXPECT_EQ(recastMesh->getMesh().getIndices(), std::vector<int>({ 2, 1, 0 }));
        EXPECT_EQ(recastMesh->getMesh().getAreaTypes(), std::vector<AreaType>({ AreaType_ground }));
    }

    TEST_F(DetourNavigatorRecastMeshBuilderTest, add_transformed_bhv_triangle_mesh_shape)
    {
        TestMesh mesh;
        mesh.addTriangle(Misc::Vec3f(-1, -1, 0), Misc::Vec3f(-1, 1, 0), Misc::Vec3f(1, -1, 0));
        GeometryFixture shape(mesh);
        RecastMeshBuilder builder(mBounds);
        builder.addObject(shape.view(),
            (glm::translate(glm::dmat4(1), glm::dvec3(1, 2, 3)) * glm::scale(glm::dmat4(1), glm::dvec3(1, 2, 3))),
            AreaType_ground, mObjectTransform);
        const auto recastMesh = std::move(builder).create(mVersion);
        EXPECT_EQ(recastMesh->getMesh().getVertices(),
            std::vector<float>({
                0,
                0,
                3, // vertex 0
                0,
                4,
                3, // vertex 1
                2,
                0,
                3, // vertex 2
            }))
            << recastMesh->getMesh().getVertices();
        EXPECT_EQ(recastMesh->getMesh().getIndices(), std::vector<int>({ 2, 1, 0 }));
        EXPECT_EQ(recastMesh->getMesh().getAreaTypes(), std::vector<AreaType>({ AreaType_ground }));
    }

    TEST_F(DetourNavigatorRecastMeshBuilderTest, add_heightfield_terrian_shape)
    {
        const std::array<double, 4> heightfieldData{ { 0, 0, 0, 0 } };
        GeometryFixture shape(2, heightfieldData.data(), 0);
        RecastMeshBuilder builder(mBounds);
        builder.addObject(shape.view(), (glm::dmat4(1.)), AreaType_ground, mObjectTransform);
        const auto recastMesh = std::move(builder).create(mVersion);
        EXPECT_EQ(recastMesh->getMesh().getVertices(),
            std::vector<float>({
                -0.5,
                -0.5,
                0, // vertex 0
                -0.5,
                0.5,
                0, // vertex 1
                0.5,
                -0.5,
                0, // vertex 2
                0.5,
                0.5,
                0, // vertex 3
            }))
            << recastMesh->getMesh().getVertices();
        EXPECT_EQ(recastMesh->getMesh().getIndices(), std::vector<int>({ 0, 1, 2, 2, 1, 3 }));
        EXPECT_EQ(recastMesh->getMesh().getAreaTypes(), std::vector<AreaType>({ AreaType_ground, AreaType_ground }));
    }

    TEST_F(DetourNavigatorRecastMeshBuilderTest, add_box_shape_should_produce_12_triangles)
    {
        GeometryFixture shape(Misc::Vec3f(1, 1, 2));
        RecastMeshBuilder builder(mBounds);
        builder.addObject(shape.view(), (glm::dmat4(1.)), AreaType_ground, mObjectTransform);
        const auto recastMesh = std::move(builder).create(mVersion);
        EXPECT_EQ(recastMesh->getMesh().getVertices(),
            std::vector<float>({
                -1,
                -1,
                -2, // vertex 0
                -1,
                -1,
                2, // vertex 1
                -1,
                1,
                -2, // vertex 2
                -1,
                1,
                2, // vertex 3
                1,
                -1,
                -2, // vertex 4
                1,
                -1,
                2, // vertex 5
                1,
                1,
                -2, // vertex 6
                1,
                1,
                2, // vertex 7
            }))
            << recastMesh->getMesh().getVertices();
        EXPECT_EQ(recastMesh->getMesh().getIndices(),
            std::vector<int>({
                0,
                1,
                5, // triangle 0
                0,
                2,
                3, // triangle 1
                0,
                4,
                6, // triangle 2
                1,
                3,
                7, // triangle 3
                2,
                6,
                7, // triangle 4
                3,
                1,
                0, // triangle 5
                4,
                5,
                7, // triangle 6
                5,
                4,
                0, // triangle 7
                6,
                2,
                0, // triangle 8
                7,
                3,
                2, // triangle 9
                7,
                5,
                1, // triangle 10
                7,
                6,
                4, // triangle 11
            }))
            << recastMesh->getMesh().getIndices();
        EXPECT_EQ(recastMesh->getMesh().getAreaTypes(), std::vector<AreaType>(12, AreaType_ground));
    }

    TEST_F(DetourNavigatorRecastMeshBuilderTest, add_compound_shape)
    {
        TestMesh mesh1;
        mesh1.addTriangle(Misc::Vec3f(-1, -1, 0), Misc::Vec3f(-1, 1, 0), Misc::Vec3f(1, -1, 0));
        GeometryFixture triangle1(mesh1);
        GeometryFixture box(Misc::Vec3f(1, 1, 2));
        TestMesh mesh2;
        mesh2.addTriangle(Misc::Vec3f(1, 1, 0), Misc::Vec3f(-1, 1, 0), Misc::Vec3f(1, -1, 0));
        GeometryFixture triangle2(mesh2);
        GeometryFixture shape;
        shape.add(glm::dmat4(1.), triangle1);
        shape.add(glm::dmat4(1.), box);
        shape.add(glm::dmat4(1.), triangle2);
        RecastMeshBuilder builder(mBounds);
        builder.addObject(shape.view(), (glm::dmat4(1.)), AreaType_ground, mObjectTransform);
        const auto recastMesh = std::move(builder).create(mVersion);
        EXPECT_EQ(recastMesh->getMesh().getVertices(),
            std::vector<float>({
                -1,
                -1,
                -2, // vertex 0
                -1,
                -1,
                0, // vertex 1
                -1,
                -1,
                2, // vertex 2
                -1,
                1,
                -2, // vertex 3
                -1,
                1,
                0, // vertex 4
                -1,
                1,
                2, // vertex 5
                1,
                -1,
                -2, // vertex 6
                1,
                -1,
                0, // vertex 7
                1,
                -1,
                2, // vertex 8
                1,
                1,
                -2, // vertex 9
                1,
                1,
                0, // vertex 10
                1,
                1,
                2, // vertex 11
            }))
            << recastMesh->getMesh().getVertices();
        EXPECT_EQ(recastMesh->getMesh().getIndices(),
            std::vector<int>({
                0,
                2,
                8, // triangle 0
                0,
                3,
                5, // triangle 1
                0,
                6,
                9, // triangle 2
                2,
                5,
                11, // triangle 3
                3,
                9,
                11, // triangle 4
                5,
                2,
                0, // triangle 5
                6,
                8,
                11, // triangle 6
                7,
                4,
                1, // triangle 7
                7,
                4,
                10, // triangle 8
                8,
                6,
                0, // triangle 9
                9,
                3,
                0, // triangle 10
                11,
                5,
                3, // triangle 11
                11,
                8,
                2, // triangle 12
                11,
                9,
                6, // triangle 13
            }))
            << recastMesh->getMesh().getIndices();
        EXPECT_EQ(recastMesh->getMesh().getAreaTypes(), std::vector<AreaType>(14, AreaType_ground));
    }

    TEST_F(DetourNavigatorRecastMeshBuilderTest, add_transformed_compound_shape)
    {
        TestMesh mesh;
        mesh.addTriangle(Misc::Vec3f(-1, -1, 0), Misc::Vec3f(-1, 1, 0), Misc::Vec3f(1, -1, 0));
        GeometryFixture triangle(mesh);
        GeometryFixture shape;
        shape.add(glm::dmat4(1.), triangle);
        RecastMeshBuilder builder(mBounds);
        builder.addObject(shape.view(),
            (glm::translate(glm::dmat4(1), glm::dvec3(1, 2, 3)) * glm::scale(glm::dmat4(1), glm::dvec3(1, 2, 3))),
            AreaType_ground, mObjectTransform);
        const auto recastMesh = std::move(builder).create(mVersion);
        EXPECT_EQ(recastMesh->getMesh().getVertices(),
            std::vector<float>({
                0,
                0,
                3, // vertex 0
                0,
                4,
                3, // vertex 1
                2,
                0,
                3, // vertex 2
            }))
            << recastMesh->getMesh().getVertices();
        EXPECT_EQ(recastMesh->getMesh().getIndices(), std::vector<int>({ 2, 1, 0 }));
        EXPECT_EQ(recastMesh->getMesh().getAreaTypes(), std::vector<AreaType>({ AreaType_ground }));
    }

    TEST_F(DetourNavigatorRecastMeshBuilderTest, add_transformed_compound_shape_with_transformed_bhv_triangle_shape)
    {
        TestMesh mesh;
        mesh.addTriangle(Misc::Vec3f(-1, -1, 0), Misc::Vec3f(-1, 1, 0), Misc::Vec3f(1, -1, 0));
        GeometryFixture triangle(mesh);
        GeometryFixture shape;
        shape.add(glm::translate(glm::dmat4(1), glm::dvec3(1, 2, 3)) * glm::scale(glm::dmat4(1), glm::dvec3(1, 2, 3)),
            triangle);
        RecastMeshBuilder builder(mBounds);
        builder.addObject(shape.view(),
            (glm::translate(glm::dmat4(1), glm::dvec3(1, 2, 3)) * glm::scale(glm::dmat4(1), glm::dvec3(1, 2, 3))),
            AreaType_ground, mObjectTransform);
        const auto recastMesh = std::move(builder).create(mVersion);
        EXPECT_EQ(recastMesh->getMesh().getVertices(),
            std::vector<float>({
                1,
                2,
                12, // vertex 0
                1,
                10,
                12, // vertex 1
                3,
                2,
                12, // vertex 2
            }))
            << recastMesh->getMesh().getVertices();
        EXPECT_EQ(recastMesh->getMesh().getIndices(), std::vector<int>({ 2, 1, 0 }));
        EXPECT_EQ(recastMesh->getMesh().getAreaTypes(), std::vector<AreaType>({ AreaType_ground }));
    }

    TEST_F(DetourNavigatorRecastMeshBuilderTest, without_bounds_add_bhv_triangle_shape_should_not_filter_by_bounds)
    {
        TestMesh mesh;
        mesh.addTriangle(Misc::Vec3f(-1, -1, 0), Misc::Vec3f(-1, 1, 0), Misc::Vec3f(1, -1, 0));
        mesh.addTriangle(Misc::Vec3f(-3, -3, 0), Misc::Vec3f(-3, -2, 0), Misc::Vec3f(-2, -3, 0));
        GeometryFixture shape(mesh);
        RecastMeshBuilder builder(mBounds);
        builder.addObject(shape.view(), (glm::dmat4(1.)), AreaType_ground, mObjectTransform);
        const auto recastMesh = std::move(builder).create(mVersion);
        EXPECT_EQ(recastMesh->getMesh().getVertices(),
            std::vector<float>({
                -3,
                -3,
                0, // vertex 0
                -3,
                -2,
                0, // vertex 1
                -2,
                -3,
                0, // vertex 2
                -1,
                -1,
                0, // vertex 3
                -1,
                1,
                0, // vertex 4
                1,
                -1,
                0, // vertex 5
            }))
            << recastMesh->getMesh().getVertices();
        EXPECT_EQ(recastMesh->getMesh().getIndices(), std::vector<int>({ 2, 1, 0, 5, 4, 3 }));
        EXPECT_EQ(recastMesh->getMesh().getAreaTypes(), std::vector<AreaType>(2, AreaType_ground));
    }

    TEST_F(DetourNavigatorRecastMeshBuilderTest, with_bounds_add_bhv_triangle_shape_should_filter_by_bounds)
    {
        mBounds.mMin = Misc::Vec2f(-3, -3);
        mBounds.mMax = Misc::Vec2f(-2, -2);
        TestMesh mesh;
        mesh.addTriangle(Misc::Vec3f(-1, -1, 0), Misc::Vec3f(-1, 1, 0), Misc::Vec3f(1, -1, 0));
        mesh.addTriangle(Misc::Vec3f(-3, -3, 0), Misc::Vec3f(-3, -2, 0), Misc::Vec3f(-2, -3, 0));
        GeometryFixture shape(mesh);
        RecastMeshBuilder builder(mBounds);
        builder.addObject(shape.view(), (glm::dmat4(1.)), AreaType_ground, mObjectTransform);
        const auto recastMesh = std::move(builder).create(mVersion);
        EXPECT_EQ(recastMesh->getMesh().getVertices(),
            std::vector<float>({
                -3,
                -3,
                0, // vertex 0
                -3,
                -2,
                0, // vertex 1
                -2,
                -3,
                0, // vertex 2
            }))
            << recastMesh->getMesh().getVertices();
        EXPECT_EQ(recastMesh->getMesh().getIndices(), std::vector<int>({ 2, 1, 0 }));
        EXPECT_EQ(recastMesh->getMesh().getAreaTypes(), std::vector<AreaType>({ AreaType_ground }));
    }

    TEST_F(
        DetourNavigatorRecastMeshBuilderTest, with_bounds_add_rotated_by_x_bhv_triangle_shape_should_filter_by_bounds)
    {
        mBounds.mMin = Misc::Vec2f(-5, -5);
        mBounds.mMax = Misc::Vec2f(5, -2);
        TestMesh mesh;
        mesh.addTriangle(Misc::Vec3f(0, -1, -1), Misc::Vec3f(0, -1, -1), Misc::Vec3f(0, 1, -1));
        mesh.addTriangle(Misc::Vec3f(0, -3, -3), Misc::Vec3f(0, -3, -2), Misc::Vec3f(0, -2, -3));
        GeometryFixture shape(mesh);
        RecastMeshBuilder builder(mBounds);
        builder.addObject(shape.view(), (glm::rotate(glm::dmat4(1), -(std::numbers::pi / 4), glm::dvec3(1, 0, 0))),
            AreaType_ground, mObjectTransform);
        const auto recastMesh = std::move(builder).create(mVersion);
        EXPECT_THAT(recastMesh->getMesh().getVertices(),
            Pointwise(FloatNear(1e-5f),
                std::vector<float>({
                    0,
                    -4.24264049530029296875f,
                    4.44089209850062616169452667236328125e-16f, // vertex 0
                    0,
                    -3.535533905029296875f,
                    -0.707106769084930419921875f, // vertex 1
                    0,
                    -3.535533905029296875f,
                    0.707106769084930419921875f, // vertex 2
                })))
            << recastMesh->getMesh().getVertices();
        EXPECT_EQ(recastMesh->getMesh().getIndices(), std::vector<int>({ 1, 2, 0 }));
        EXPECT_EQ(recastMesh->getMesh().getAreaTypes(), std::vector<AreaType>({ AreaType_ground }));
    }

    TEST_F(
        DetourNavigatorRecastMeshBuilderTest, with_bounds_add_rotated_by_y_bhv_triangle_shape_should_filter_by_bounds)
    {
        mBounds.mMin = Misc::Vec2f(-5, -5);
        mBounds.mMax = Misc::Vec2f(-3, 5);
        TestMesh mesh;
        mesh.addTriangle(Misc::Vec3f(-1, 0, -1), Misc::Vec3f(-1, 0, 1), Misc::Vec3f(1, 0, -1));
        mesh.addTriangle(Misc::Vec3f(-3, 0, -3), Misc::Vec3f(-3, 0, -2), Misc::Vec3f(-2, 0, -3));
        GeometryFixture shape(mesh);
        RecastMeshBuilder builder(mBounds);
        builder.addObject(shape.view(), (glm::rotate(glm::dmat4(1), (std::numbers::pi / 4), glm::dvec3(0, 1, 0))),
            AreaType_ground, mObjectTransform);
        const auto recastMesh = std::move(builder).create(mVersion);
        EXPECT_THAT(recastMesh->getMesh().getVertices(),
            Pointwise(FloatNear(1e-5f),
                std::vector<float>({
                    -4.24264049530029296875f,
                    0,
                    4.44089209850062616169452667236328125e-16f, // vertex 0
                    -3.535533905029296875f,
                    0,
                    -0.707106769084930419921875f, // vertex 1
                    -3.535533905029296875f,
                    0,
                    0.707106769084930419921875f, // vertex 2
                })))
            << recastMesh->getMesh().getVertices();
        EXPECT_EQ(recastMesh->getMesh().getIndices(), std::vector<int>({ 1, 2, 0 }));
        EXPECT_EQ(recastMesh->getMesh().getAreaTypes(), std::vector<AreaType>({ AreaType_ground }));
    }

    TEST_F(
        DetourNavigatorRecastMeshBuilderTest, with_bounds_add_rotated_by_z_bhv_triangle_shape_should_filter_by_bounds)
    {
        mBounds.mMin = Misc::Vec2f(-5, -5);
        mBounds.mMax = Misc::Vec2f(-1, -1);
        TestMesh mesh;
        mesh.addTriangle(Misc::Vec3f(-1, -1, 0), Misc::Vec3f(-1, 1, 0), Misc::Vec3f(1, -1, 0));
        mesh.addTriangle(Misc::Vec3f(-3, -3, 0), Misc::Vec3f(-3, -2, 0), Misc::Vec3f(-2, -3, 0));
        GeometryFixture shape(mesh);
        RecastMeshBuilder builder(mBounds);
        builder.addObject(shape.view(), (glm::rotate(glm::dmat4(1), (std::numbers::pi / 4), glm::dvec3(0, 0, 1))),
            AreaType_ground, mObjectTransform);
        const auto recastMesh = std::move(builder).create(mVersion);
        EXPECT_THAT(recastMesh->getMesh().getVertices(),
            Pointwise(FloatNear(1e-5f),
                std::vector<float>({
                    -1.41421353816986083984375f,
                    -1.1102230246251565404236316680908203125e-16f,
                    0, // vertex 0
                    1.1102230246251565404236316680908203125e-16f,
                    -1.41421353816986083984375f,
                    0, // vertex 1
                    1.41421353816986083984375f,
                    1.1102230246251565404236316680908203125e-16f,
                    0, // vertex 2
                })))
            << recastMesh->getMesh().getVertices();
        EXPECT_EQ(recastMesh->getMesh().getIndices(), std::vector<int>({ 2, 0, 1 }));
        EXPECT_EQ(recastMesh->getMesh().getAreaTypes(), std::vector<AreaType>({ AreaType_ground }));
    }

    TEST_F(DetourNavigatorRecastMeshBuilderTest, flags_values_should_be_corresponding_to_added_objects)
    {
        TestMesh mesh1;
        mesh1.addTriangle(Misc::Vec3f(-1, -1, 0), Misc::Vec3f(-1, 1, 0), Misc::Vec3f(1, -1, 0));
        GeometryFixture shape1(mesh1);
        TestMesh mesh2;
        mesh2.addTriangle(Misc::Vec3f(-3, -3, 0), Misc::Vec3f(-3, -2, 0), Misc::Vec3f(-2, -3, 0));
        GeometryFixture shape2(mesh2);
        RecastMeshBuilder builder(mBounds);
        builder.addObject(shape1.view(), (glm::dmat4(1.)), AreaType_ground, mObjectTransform);
        builder.addObject(shape2.view(), (glm::dmat4(1.)), AreaType_null, mObjectTransform);
        const auto recastMesh = std::move(builder).create(mVersion);
        EXPECT_EQ(recastMesh->getMesh().getVertices(),
            std::vector<float>({
                -3,
                -3,
                0, // vertex 0
                -3,
                -2,
                0, // vertex 1
                -2,
                -3,
                0, // vertex 2
                -1,
                -1,
                0, // vertex 3
                -1,
                1,
                0, // vertex 4
                1,
                -1,
                0, // vertex 5
            }))
            << recastMesh->getMesh().getVertices();
        EXPECT_EQ(recastMesh->getMesh().getIndices(), std::vector<int>({ 2, 1, 0, 5, 4, 3 }));
        EXPECT_EQ(recastMesh->getMesh().getAreaTypes(), std::vector<AreaType>({ AreaType_null, AreaType_ground }));
    }

    TEST_F(DetourNavigatorRecastMeshBuilderTest, add_water_then_get_water_should_return_it)
    {
        RecastMeshBuilder builder(mBounds);
        builder.addWater(Misc::Vec2i(1, 2), Water{ 1000, 300.0f });
        const auto recastMesh = std::move(builder).create(mVersion);
        EXPECT_EQ(
            recastMesh->getWater(), std::vector<CellWater>({ CellWater{ Misc::Vec2i(1, 2), Water{ 1000, 300.0f } } }));
    }

    TEST_F(DetourNavigatorRecastMeshBuilderTest, add_bhv_triangle_mesh_shape_with_duplicated_vertices)
    {
        TestMesh mesh;
        mesh.addTriangle(Misc::Vec3f(-1, -1, 0), Misc::Vec3f(-1, 1, 0), Misc::Vec3f(1, -1, 0));
        mesh.addTriangle(Misc::Vec3f(1, 1, 0), Misc::Vec3f(-1, 1, 0), Misc::Vec3f(1, -1, 0));
        GeometryFixture shape(mesh);

        RecastMeshBuilder builder(mBounds);
        builder.addObject(shape.view(), (glm::dmat4(1.)), AreaType_ground, mObjectTransform);
        const auto recastMesh = std::move(builder).create(mVersion);
        EXPECT_EQ(recastMesh->getMesh().getVertices(),
            std::vector<float>({
                -1,
                -1,
                0, // vertex 0
                -1,
                1,
                0, // vertex 1
                1,
                -1,
                0, // vertex 2
                1,
                1,
                0, // vertex 3
            }))
            << recastMesh->getMesh().getVertices();
        EXPECT_EQ(recastMesh->getMesh().getIndices(), std::vector<int>({ 2, 1, 0, 2, 1, 3 }));
        EXPECT_EQ(recastMesh->getMesh().getAreaTypes(), std::vector<AreaType>({ AreaType_ground, AreaType_ground }));
    }

    TEST_F(DetourNavigatorRecastMeshBuilderTest, add_flat_heightfield_should_add_intersection)
    {
        const Misc::Vec2i cellPosition(0, 0);
        const int cellSize = 1000;
        const float height = 10;
        mBounds.mMin = Misc::Vec2f(100, 100);
        RecastMeshBuilder builder(mBounds);
        builder.addHeightfield(cellPosition, cellSize, height);
        const auto recastMesh = std::move(builder).create(mVersion);
        EXPECT_EQ(recastMesh->getFlatHeightfields(),
            std::vector<FlatHeightfield>({
                FlatHeightfield{ cellPosition, cellSize, height },
            }));
    }

    TEST_F(DetourNavigatorRecastMeshBuilderTest, add_heightfield_inside_tile)
    {
        constexpr std::size_t size = 3;
        constexpr std::array<float, size * size> heights{ {
            0,
            1,
            2, // row 0
            3,
            4,
            5, // row 1
            6,
            7,
            8, // row 2
        } };
        const Misc::Vec2i cellPosition(0, 0);
        const int cellSize = 1000;
        const float minHeight = 0;
        const float maxHeight = 8;
        RecastMeshBuilder builder(mBounds);
        builder.addHeightfield(cellPosition, cellSize, heights.data(), size, minHeight, maxHeight);
        const auto recastMesh = std::move(builder).create(mVersion);
        Heightfield expected;
        expected.mCellPosition = cellPosition;
        expected.mCellSize = cellSize;
        expected.mLength = size;
        expected.mMinHeight = minHeight;
        expected.mMaxHeight = maxHeight;
        expected.mHeights.assign(heights.begin(), heights.end());
        expected.mOriginalSize = 3;
        expected.mMinX = 0;
        expected.mMinY = 0;
        EXPECT_EQ(recastMesh->getHeightfields(), std::vector<Heightfield>({ expected }));
    }

    TEST_F(DetourNavigatorRecastMeshBuilderTest, add_heightfield_to_shifted_cell_inside_tile)
    {
        constexpr std::size_t size = 3;
        constexpr std::array<float, size * size> heights{ {
            0,
            1,
            2, // row 0
            3,
            4,
            5, // row 1
            6,
            7,
            8, // row 2
        } };
        const Misc::Vec2i cellPosition(1, 2);
        const int cellSize = 1000;
        const float minHeight = 0;
        const float maxHeight = 8;
        RecastMeshBuilder builder(maxCellTileBounds(cellPosition, cellSize));
        builder.addHeightfield(cellPosition, cellSize, heights.data(), size, minHeight, maxHeight);
        const auto recastMesh = std::move(builder).create(mVersion);
        Heightfield expected;
        expected.mCellPosition = cellPosition;
        expected.mCellSize = cellSize;
        expected.mLength = size;
        expected.mMinHeight = minHeight;
        expected.mMaxHeight = maxHeight;
        expected.mHeights.assign(heights.begin(), heights.end());
        expected.mOriginalSize = 3;
        expected.mMinX = 0;
        expected.mMinY = 0;
        EXPECT_EQ(recastMesh->getHeightfields(), std::vector<Heightfield>({ expected }));
    }

    TEST_F(DetourNavigatorRecastMeshBuilderTest, add_heightfield_should_add_intersection)
    {
        constexpr std::size_t size = 3;
        constexpr std::array<float, 3 * 3> heights{ {
            0,
            1,
            2, // row 0
            3,
            4,
            5, // row 1
            6,
            7,
            8, // row 2
        } };
        const Misc::Vec2i cellPosition(0, 0);
        const int cellSize = 1000;
        const float minHeight = 0;
        const float maxHeight = 8;
        mBounds.mMin = Misc::Vec2f(750, 750);
        RecastMeshBuilder builder(mBounds);
        builder.addHeightfield(cellPosition, cellSize, heights.data(), size, minHeight, maxHeight);
        const auto recastMesh = std::move(builder).create(mVersion);
        Heightfield expected;
        expected.mCellPosition = cellPosition;
        expected.mCellSize = cellSize;
        expected.mLength = 2;
        expected.mMinHeight = 0;
        expected.mMaxHeight = 8;
        expected.mHeights = {
            4,
            5, // row 0
            7,
            8, // row 1
        };
        expected.mOriginalSize = 3;
        expected.mMinX = 1;
        expected.mMinY = 1;
        EXPECT_EQ(recastMesh->getHeightfields(), std::vector<Heightfield>({ expected }));
    }
}
