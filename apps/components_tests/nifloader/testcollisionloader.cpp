#include "../nif/node.hpp"

#include <components/misc/convert.hpp>

#include <components/nif/collisionloader.hpp>
#include <components/nif/data.hpp>
#include <components/nif/extra.hpp>
#include <components/nif/node.hpp>

#include <gmock/gmock.h>
#include <gtest/gtest.h>

namespace
{
    void addTriangle(Physics::TriangleMesh& mesh, osg::Vec3f a, osg::Vec3f b, osg::Vec3f c)
    {
        const auto first = static_cast<std::uint32_t>(mesh.mVertices.size());
        mesh.mVertices.insert(mesh.mVertices.end(), { a, b, c });
        mesh.mTriangles.push_back({ first, first + 1, first + 2 });
    }

    bool sameChildren(const std::vector<Resource::CollisionChild>& a, const std::vector<Resource::CollisionChild>& b)
    {
        using Mesh = std::shared_ptr<const Physics::TriangleMesh>;
        if (a.size() != b.size())
            return false;
        for (std::size_t i = 0; i < a.size(); ++i)
        {
            for (int j = 0; j < 16; ++j)
                if (std::abs(glm::value_ptr(a[i].mTransform)[j] - glm::value_ptr(b[i].mTransform)[j]) > 1e-5)
                    return false;
            if ((a[i].mScale - b[i].mScale).length() > 1e-5)
                return false;
            const auto& left = *std::get<Mesh>(a[i].mShape);
            const auto& right = *std::get<Mesh>(b[i].mShape);
            if (left.mTriangles.size() != right.mTriangles.size())
                return false;
            for (std::size_t j = 0; j < left.mTriangles.size(); ++j)
                for (int k = 0; k < 3; ++k)
                    if ((left.mVertices.at(left.mTriangles[j][k]) - right.mVertices.at(right.mTriangles[j][k])).length()
                        > 1e-5)
                        return false;
        }
        return true;
    }
}

namespace Resource
{
    static bool operator==(const CollisionShape& a, const CollisionShape& b)
    {
        return !a.mRoot && !b.mRoot && sameChildren(a.mChildren, b.mChildren) && sameChildren(a.mAvoid, b.mAvoid)
            && a.mCollisionBox.mExtents == b.mCollisionBox.mExtents
            && a.mCollisionBox.mCenter == b.mCollisionBox.mCenter && a.mVisualCollisionType == b.mVisualCollisionType
            && a.mAnimatedShapes == b.mAnimatedShapes;
    }
}

namespace
{
    using namespace testing;
    using namespace Nif::Testing;
    using Nif::CollisionLoader;

    constexpr VFS::Path::NormalizedView testNif("test.nif");
    constexpr VFS::Path::NormalizedView xtestNif("xtest.nif");

    void copy(const osg::Matrixf& src, Nif::NiTransform& dst)
    {
        dst.mTranslation = src.getTrans();
        for (int row = 0; row < 3; ++row)
            for (int column = 0; column < 3; ++column)
                dst.mRotation.mValues[row][column] = static_cast<float>(src(column, row));
    }

    struct TestCollisionLoader : Test
    {
        CollisionLoader mLoader;
        Nif::NiAVObject mNode;
        Nif::NiAVObject mNode2;
        Nif::NiNode mNiNode;
        Nif::NiNode mNiNode2;
        Nif::NiNode mNiNode3;
        Nif::NiTriShapeData mNiTriShapeData;
        Nif::NiTriShape mNiTriShape;
        Nif::NiTriShapeData mNiTriShapeData2;
        Nif::NiTriShape mNiTriShape2;
        Nif::NiTriStripsData mNiTriStripsData;
        Nif::NiTriStrips mNiTriStrips;
        Nif::NiSkinInstance mNiSkinInstance;
        Nif::NiStringExtraData mNiStringExtraData;
        Nif::NiStringExtraData mNiStringExtraData2;
        Nif::NiIntegerExtraData mNiIntegerExtraData;
        Nif::NiTimeController mController;
        osg::Matrixf mTransform = osg::Matrixf::rotate(0.5f, osg::Vec3f(1, 0, 0)) * osg::Matrixf::translate(1, 2, 3);
        osg::Matrixf mTransformScale2
            = osg::Matrixf::rotate(0.5f, osg::Vec3f(1, 0, 0)) * osg::Matrixf::translate(2, 4, 6);
        osg::Matrixf mTransformScale3
            = osg::Matrixf::rotate(0.5f, osg::Vec3f(1, 0, 0)) * osg::Matrixf::translate(3, 6, 9);
        osg::Matrixf mTransformScale4
            = osg::Matrixf::rotate(0.5f, osg::Vec3f(1, 0, 0)) * osg::Matrixf::translate(4, 8, 12);
        const std::string mHash = "hash";

        TestCollisionLoader()
        {
            init(mNode);
            init(mNode2);
            init(mNiNode);
            init(mNiNode2);
            init(mNiNode3);
            init(mNiTriShape);
            init(mNiTriShape2);
            init(mNiTriStrips);
            init(mNiSkinInstance);
            init(mNiStringExtraData);
            init(mNiStringExtraData2);
            init(mController);

            mNiTriShapeData.mRecordType = Nif::RC_NiTriShapeData;
            mNiTriShapeData.mVertices = { osg::Vec3f(0, 0, 0), osg::Vec3f(1, 0, 0), osg::Vec3f(1, 1, 0) };
            mNiTriShapeData.mNumTriangles = 1;
            mNiTriShapeData.mTriangles = { 0, 1, 2 };
            mNiTriShape.mData = Nif::NiGeometryDataPtr(&mNiTriShapeData);

            mNiTriShapeData2.mRecordType = Nif::RC_NiTriShapeData;
            mNiTriShapeData2.mVertices = { osg::Vec3f(0, 0, 1), osg::Vec3f(1, 0, 1), osg::Vec3f(1, 1, 1) };
            mNiTriShapeData2.mNumTriangles = 1;
            mNiTriShapeData2.mTriangles = { 0, 1, 2 };
            mNiTriShape2.mData = Nif::NiGeometryDataPtr(&mNiTriShapeData2);

            mNiTriStripsData.mRecordType = Nif::RC_NiTriStripsData;
            mNiTriStripsData.mVertices
                = { osg::Vec3f(0, 0, 0), osg::Vec3f(1, 0, 0), osg::Vec3f(1, 1, 0), osg::Vec3f(0, 1, 0) };
            mNiTriStripsData.mNumTriangles = 2;
            mNiTriStripsData.mStrips = { { 0, 1, 2, 3 } };
            mNiTriStrips.mData = Nif::NiGeometryDataPtr(&mNiTriStripsData);
        }
    };

    TEST_F(TestCollisionLoader, for_zero_num_roots_should_return_default)
    {
        Nif::NIFFile file(testNif);
        file.mHash = mHash;

        const auto result = mLoader.load(file);

        Resource::CollisionShape expected;

        EXPECT_EQ(*result, expected);
        EXPECT_EQ(result->mFileName, "test.nif");
        EXPECT_EQ(result->mFileHash, mHash);
    }

    TEST_F(TestCollisionLoader, should_ignore_nullptr_root)
    {
        Nif::NIFFile file(testNif);
        file.mRoots.push_back(nullptr);
        file.mHash = mHash;

        const auto result = mLoader.load(file);

        Resource::CollisionShape expected;

        EXPECT_EQ(*result, expected);
    }

    TEST_F(TestCollisionLoader, for_default_root_nif_node_should_return_default)
    {
        Nif::NIFFile file(testNif);
        file.mRoots.push_back(&mNode);
        file.mHash = mHash;

        const auto result = mLoader.load(file);

        Resource::CollisionShape expected;

        EXPECT_EQ(*result, expected);
    }

    TEST_F(TestCollisionLoader, for_default_root_collision_node_nif_node_should_return_default)
    {
        mNode.mRecordType = Nif::RC_RootCollisionNode;

        Nif::NIFFile file(testNif);
        file.mRoots.push_back(&mNode);
        file.mHash = mHash;

        const auto result = mLoader.load(file);

        Resource::CollisionShape expected;

        EXPECT_EQ(*result, expected);
    }

    TEST_F(TestCollisionLoader, for_default_root_nif_node_and_filename_starting_with_x_should_return_default)
    {
        Nif::NIFFile file(xtestNif);
        file.mRoots.push_back(&mNode);
        file.mHash = mHash;

        const auto result = mLoader.load(file);

        Resource::CollisionShape expected;

        EXPECT_EQ(*result, expected);
    }

    TEST_F(TestCollisionLoader, for_root_bounding_box_should_return_shape_with_bounding_box_data)
    {
        mNode.mName = "Bounding Box";
        mNode.mBounds.mType = Nif::BoundingVolume::Type::BOX_BV;
        mNode.mBounds.mBox.mExtents = osg::Vec3f(1, 2, 3);
        mNode.mBounds.mBox.mCenter = osg::Vec3f(-1, -2, -3);

        Nif::NIFFile file(testNif);
        file.mRoots.push_back(&mNode);
        file.mHash = mHash;

        const auto result = mLoader.load(file);

        Resource::CollisionShape expected;
        expected.mCollisionBox.mExtents = osg::Vec3f(1, 2, 3);
        expected.mCollisionBox.mCenter = osg::Vec3f(-1, -2, -3);

        EXPECT_EQ(*result, expected);
    }

    TEST_F(TestCollisionLoader, for_child_bounding_box_should_return_shape_with_bounding_box_data)
    {
        mNode.mName = "Bounding Box";
        mNode.mBounds.mType = Nif::BoundingVolume::Type::BOX_BV;
        mNode.mBounds.mBox.mExtents = osg::Vec3f(1, 2, 3);
        mNode.mBounds.mBox.mCenter = osg::Vec3f(-1, -2, -3);
        mNode.mParents.push_back(&mNiNode);
        mNiNode.mChildren = Nif::NiAVObjectList{ Nif::NiAVObjectPtr(&mNode) };

        Nif::NIFFile file(testNif);
        file.mRoots.push_back(&mNiNode);
        file.mHash = mHash;

        const auto result = mLoader.load(file);

        Resource::CollisionShape expected;
        expected.mCollisionBox.mExtents = osg::Vec3f(1, 2, 3);
        expected.mCollisionBox.mCenter = osg::Vec3f(-1, -2, -3);

        EXPECT_EQ(*result, expected);
    }

    TEST_F(TestCollisionLoader, for_root_with_bounds_and_child_bounding_box_should_use_bounding_box)
    {
        mNode.mName = "Bounding Box";
        mNode.mBounds.mType = Nif::BoundingVolume::Type::BOX_BV;
        mNode.mBounds.mBox.mExtents = osg::Vec3f(1, 2, 3);
        mNode.mBounds.mBox.mCenter = osg::Vec3f(-1, -2, -3);
        mNode.mParents.push_back(&mNiNode);

        mNiNode.mBounds.mType = Nif::BoundingVolume::Type::BOX_BV;
        mNiNode.mBounds.mBox.mExtents = osg::Vec3f(4, 5, 6);
        mNiNode.mBounds.mBox.mCenter = osg::Vec3f(-4, -5, -6);
        mNiNode.mChildren = Nif::NiAVObjectList{ Nif::NiAVObjectPtr(&mNode) };

        Nif::NIFFile file(testNif);
        file.mRoots.push_back(&mNiNode);
        file.mHash = mHash;

        const auto result = mLoader.load(file);

        Resource::CollisionShape expected;
        expected.mCollisionBox.mExtents = osg::Vec3f(1, 2, 3);
        expected.mCollisionBox.mCenter = osg::Vec3f(-1, -2, -3);

        EXPECT_EQ(*result, expected);
    }

    TEST_F(
        TestCollisionLoader, for_root_and_two_children_where_both_with_bounds_but_one_is_bounding_box_use_bounding_box)
    {
        mNode.mName = "Bounding Box";
        mNode.mBounds.mType = Nif::BoundingVolume::Type::BOX_BV;
        mNode.mBounds.mBox.mExtents = osg::Vec3f(1, 2, 3);
        mNode.mBounds.mBox.mCenter = osg::Vec3f(-1, -2, -3);
        mNode.mParents.push_back(&mNiNode);

        mNode2.mBounds.mType = Nif::BoundingVolume::Type::BOX_BV;
        mNode2.mBounds.mBox.mExtents = osg::Vec3f(4, 5, 6);
        mNode2.mBounds.mBox.mCenter = osg::Vec3f(-4, -5, -6);
        mNode2.mParents.push_back(&mNiNode);

        mNiNode.mBounds.mType = Nif::BoundingVolume::Type::BOX_BV;
        mNiNode.mBounds.mBox.mExtents = osg::Vec3f(7, 8, 9);
        mNiNode.mBounds.mBox.mCenter = osg::Vec3f(-7, -8, -9);
        mNiNode.mChildren = Nif::NiAVObjectList{ Nif::NiAVObjectPtr(&mNode), Nif::NiAVObjectPtr(&mNode2) };

        Nif::NIFFile file(testNif);
        file.mRoots.push_back(&mNiNode);
        file.mHash = mHash;

        const auto result = mLoader.load(file);

        Resource::CollisionShape expected;
        expected.mCollisionBox.mExtents = osg::Vec3f(1, 2, 3);
        expected.mCollisionBox.mCenter = osg::Vec3f(-1, -2, -3);

        EXPECT_EQ(*result, expected);
    }

    TEST_F(TestCollisionLoader,
        for_root_and_two_children_where_both_with_bounds_but_second_is_bounding_box_use_bounding_box)
    {
        mNode.mBounds.mType = Nif::BoundingVolume::Type::BOX_BV;
        mNode.mBounds.mBox.mExtents = osg::Vec3f(1, 2, 3);
        mNode.mBounds.mBox.mCenter = osg::Vec3f(-1, -2, -3);
        mNode.mParents.push_back(&mNiNode);

        mNode2.mName = "Bounding Box";
        mNode2.mBounds.mType = Nif::BoundingVolume::Type::BOX_BV;
        mNode2.mBounds.mBox.mExtents = osg::Vec3f(4, 5, 6);
        mNode2.mBounds.mBox.mCenter = osg::Vec3f(-4, -5, -6);
        mNode2.mParents.push_back(&mNiNode);

        mNiNode.mBounds.mType = Nif::BoundingVolume::Type::BOX_BV;
        mNiNode.mBounds.mBox.mExtents = osg::Vec3f(7, 8, 9);
        mNiNode.mBounds.mBox.mCenter = osg::Vec3f(-7, -8, -9);
        mNiNode.mChildren = Nif::NiAVObjectList{ Nif::NiAVObjectPtr(&mNode), Nif::NiAVObjectPtr(&mNode2) };

        Nif::NIFFile file(testNif);
        file.mRoots.push_back(&mNiNode);
        file.mHash = mHash;

        const auto result = mLoader.load(file);

        Resource::CollisionShape expected;
        expected.mCollisionBox.mExtents = osg::Vec3f(4, 5, 6);
        expected.mCollisionBox.mCenter = osg::Vec3f(-4, -5, -6);

        EXPECT_EQ(*result, expected);
    }

    TEST_F(TestCollisionLoader, for_root_nif_node_with_bounds_should_return_shape_with_null_collision_shape)
    {
        mNode.mBounds.mType = Nif::BoundingVolume::Type::BOX_BV;
        mNode.mBounds.mBox.mExtents = osg::Vec3f(1, 2, 3);
        mNode.mBounds.mBox.mCenter = osg::Vec3f(-1, -2, -3);

        Nif::NIFFile file(testNif);
        file.mRoots.push_back(&mNode);
        file.mHash = mHash;

        const auto result = mLoader.load(file);

        Resource::CollisionShape expected;

        EXPECT_EQ(*result, expected);
    }

    TEST_F(TestCollisionLoader, for_tri_shape_root_node_should_return_static_shape)
    {
        Nif::NIFFile file(testNif);
        file.mRoots.push_back(&mNiTriShape);
        file.mHash = mHash;

        const auto result = mLoader.load(file);

        auto triangles = std::make_shared<Physics::TriangleMesh>();
        addTriangle(*triangles, osg::Vec3f(0, 0, 0), osg::Vec3f(1, 0, 0), osg::Vec3f(1, 1, 0));

        std::vector<Resource::CollisionChild> compound;
        compound.push_back({ triangles, Misc::Convert::toGlm(osg::Matrixf::identity()), osg::Vec3f(1, 1, 1) });

        Resource::CollisionShape expected;
        expected.mChildren = std::move(compound);

        EXPECT_EQ(*result, expected);
    }

    TEST_F(TestCollisionLoader, for_tri_shape_root_node_with_bounds_should_return_static_shape)
    {
        mNiTriShape.mBounds.mType = Nif::BoundingVolume::Type::BOX_BV;
        mNiTriShape.mBounds.mBox.mExtents = osg::Vec3f(1, 2, 3);
        mNiTriShape.mBounds.mBox.mCenter = osg::Vec3f(-1, -2, -3);

        Nif::NIFFile file(testNif);
        file.mRoots.push_back(&mNiTriShape);
        file.mHash = mHash;

        const auto result = mLoader.load(file);

        auto triangles = std::make_shared<Physics::TriangleMesh>();
        addTriangle(*triangles, osg::Vec3f(0, 0, 0), osg::Vec3f(1, 0, 0), osg::Vec3f(1, 1, 0));

        std::vector<Resource::CollisionChild> compound;
        compound.push_back({ triangles, Misc::Convert::toGlm(osg::Matrixf::identity()), osg::Vec3f(1, 1, 1) });

        Resource::CollisionShape expected;
        expected.mChildren = std::move(compound);

        EXPECT_EQ(*result, expected);
    }

    TEST_F(TestCollisionLoader, for_tri_shape_child_node_should_return_static_shape)
    {
        mNiTriShape.mParents.push_back(&mNiNode);
        mNiNode.mChildren = Nif::NiAVObjectList{ Nif::NiAVObjectPtr(&mNiTriShape) };

        Nif::NIFFile file(testNif);
        file.mRoots.push_back(&mNiNode);
        file.mHash = mHash;

        const auto result = mLoader.load(file);

        auto triangles = std::make_shared<Physics::TriangleMesh>();
        addTriangle(*triangles, osg::Vec3f(0, 0, 0), osg::Vec3f(1, 0, 0), osg::Vec3f(1, 1, 0));

        std::vector<Resource::CollisionChild> compound;
        compound.push_back({ triangles, Misc::Convert::toGlm(osg::Matrixf::identity()), osg::Vec3f(1, 1, 1) });

        Resource::CollisionShape expected;
        expected.mChildren = std::move(compound);

        EXPECT_EQ(*result, expected);
    }

    TEST_F(TestCollisionLoader, for_nested_tri_shape_child_should_return_static_shape)
    {
        mNiNode.mChildren = Nif::NiAVObjectList{ Nif::NiAVObjectPtr(&mNiNode2) };
        mNiNode2.mParents.push_back(&mNiNode);
        mNiNode2.mChildren = Nif::NiAVObjectList{ Nif::NiAVObjectPtr(&mNiTriShape) };
        mNiTriShape.mParents.push_back(&mNiNode2);

        Nif::NIFFile file(testNif);
        file.mRoots.push_back(&mNiNode);
        file.mHash = mHash;

        const auto result = mLoader.load(file);

        auto triangles = std::make_shared<Physics::TriangleMesh>();
        addTriangle(*triangles, osg::Vec3f(0, 0, 0), osg::Vec3f(1, 0, 0), osg::Vec3f(1, 1, 0));

        std::vector<Resource::CollisionChild> compound;
        compound.push_back({ triangles, Misc::Convert::toGlm(osg::Matrixf::identity()), osg::Vec3f(1, 1, 1) });

        Resource::CollisionShape expected;
        expected.mChildren = std::move(compound);

        EXPECT_EQ(*result, expected);
    }

    TEST_F(TestCollisionLoader, for_two_tri_shape_children_should_return_static_shape_with_all_meshes)
    {
        mNiTriShape.mParents.push_back(&mNiNode);
        mNiTriShape2.mParents.push_back(&mNiNode);
        mNiNode.mChildren = Nif::NiAVObjectList{ Nif::NiAVObjectPtr(&mNiTriShape), Nif::NiAVObjectPtr(&mNiTriShape2) };

        Nif::NIFFile file(testNif);
        file.mRoots.push_back(&mNiNode);
        file.mHash = mHash;

        const auto result = mLoader.load(file);

        auto triangles = std::make_shared<Physics::TriangleMesh>();
        addTriangle(*triangles, osg::Vec3f(0, 0, 0), osg::Vec3f(1, 0, 0), osg::Vec3f(1, 1, 0));
        auto triangles2 = std::make_shared<Physics::TriangleMesh>();
        addTriangle(*triangles2, osg::Vec3f(0, 0, 1), osg::Vec3f(1, 0, 1), osg::Vec3f(1, 1, 1));
        std::vector<Resource::CollisionChild> compound;

        compound.push_back({ triangles, Misc::Convert::toGlm(osg::Matrixf::identity()), osg::Vec3f(1, 1, 1) });
        compound.push_back({ triangles2, Misc::Convert::toGlm(osg::Matrixf::identity()), osg::Vec3f(1, 1, 1) });

        Resource::CollisionShape expected;
        expected.mChildren = std::move(compound);

        EXPECT_EQ(*result, expected);
    }

    TEST_F(TestCollisionLoader,
        for_tri_shape_child_node_and_filename_starting_with_x_and_not_empty_skin_should_return_static_shape)
    {
        mNiTriShape.mSkin = Nif::NiSkinInstancePtr(&mNiSkinInstance);
        mNiTriShape.mParents.push_back(&mNiNode);
        mNiNode.mChildren = Nif::NiAVObjectList{ Nif::NiAVObjectPtr(&mNiTriShape) };

        Nif::NIFFile file(xtestNif);
        file.mRoots.push_back(&mNiNode);
        file.mHash = mHash;

        const auto result = mLoader.load(file);

        auto triangles = std::make_shared<Physics::TriangleMesh>();
        addTriangle(*triangles, osg::Vec3f(0, 0, 0), osg::Vec3f(1, 0, 0), osg::Vec3f(1, 1, 0));
        std::vector<Resource::CollisionChild> compound;
        compound.push_back({ triangles, Misc::Convert::toGlm(osg::Matrixf::identity()), osg::Vec3f(1, 1, 1) });

        Resource::CollisionShape expected;
        expected.mChildren = std::move(compound);

        EXPECT_EQ(*result, expected);
    }

    TEST_F(TestCollisionLoader, for_tri_shape_root_node_and_filename_starting_with_x_should_return_animated_shape)
    {
        copy(mTransform, mNiTriShape.mTransform);
        mNiTriShape.mTransform.mScale = 3;

        Nif::NIFFile file(xtestNif);
        file.mRoots.push_back(&mNiTriShape);
        file.mHash = mHash;

        const auto result = mLoader.load(file);

        auto triangles = std::make_shared<Physics::TriangleMesh>();
        addTriangle(*triangles, osg::Vec3f(0, 0, 0), osg::Vec3f(1, 0, 0), osg::Vec3f(1, 1, 0));
        std::vector<Resource::CollisionChild> shape;
        shape.push_back({ triangles, Misc::Convert::toGlm(mTransform), osg::Vec3f(3, 3, 3) });
        Resource::CollisionShape expected;
        expected.mChildren = std::move(shape);
        expected.mAnimatedShapes = { { -1, 0 } };

        EXPECT_EQ(*result, expected);
    }

    TEST_F(TestCollisionLoader, for_tri_shape_child_node_and_filename_starting_with_x_should_return_animated_shape)
    {
        copy(mTransform, mNiTriShape.mTransform);
        mNiTriShape.mTransform.mScale = 3;
        mNiTriShape.mParents.push_back(&mNiNode);
        mNiNode.mChildren = Nif::NiAVObjectList{ Nif::NiAVObjectPtr(&mNiTriShape) };
        mNiNode.mTransform.mScale = 4;

        Nif::NIFFile file(xtestNif);
        file.mRoots.push_back(&mNiNode);
        file.mHash = mHash;

        const auto result = mLoader.load(file);

        auto triangles = std::make_shared<Physics::TriangleMesh>();
        addTriangle(*triangles, osg::Vec3f(0, 0, 0), osg::Vec3f(1, 0, 0), osg::Vec3f(1, 1, 0));
        std::vector<Resource::CollisionChild> shape;
        shape.push_back({ triangles, Misc::Convert::toGlm(mTransformScale4), osg::Vec3f(12, 12, 12) });
        Resource::CollisionShape expected;
        expected.mChildren = std::move(shape);
        expected.mAnimatedShapes = { { -1, 0 } };

        EXPECT_EQ(*result, expected);
    }

    TEST_F(
        TestCollisionLoader, for_two_tri_shape_children_nodes_and_filename_starting_with_x_should_return_animated_shape)
    {
        copy(mTransform, mNiTriShape.mTransform);
        mNiTriShape.mTransform.mScale = 3;
        mNiTriShape.mParents.push_back(&mNiNode);

        copy(mTransform, mNiTriShape2.mTransform);
        mNiTriShape2.mTransform.mScale = 3;
        mNiTriShape2.mParents.push_back(&mNiNode);

        mNiNode.mChildren = Nif::NiAVObjectList{ Nif::NiAVObjectPtr(&mNiTriShape), Nif::NiAVObjectPtr(&mNiTriShape2) };

        Nif::NIFFile file(xtestNif);
        file.mRoots.push_back(&mNiNode);
        file.mHash = mHash;

        const auto result = mLoader.load(file);

        auto triangles = std::make_shared<Physics::TriangleMesh>();
        addTriangle(*triangles, osg::Vec3f(0, 0, 0), osg::Vec3f(1, 0, 0), osg::Vec3f(1, 1, 0));

        auto triangles2 = std::make_shared<Physics::TriangleMesh>();
        addTriangle(*triangles2, osg::Vec3f(0, 0, 1), osg::Vec3f(1, 0, 1), osg::Vec3f(1, 1, 1));

        std::vector<Resource::CollisionChild> shape;
        shape.push_back({ triangles, Misc::Convert::toGlm(mTransform), osg::Vec3f(3, 3, 3) });
        shape.push_back({ triangles2, Misc::Convert::toGlm(mTransform), osg::Vec3f(3, 3, 3) });
        Resource::CollisionShape expected;
        expected.mChildren = std::move(shape);
        expected.mAnimatedShapes = { { -1, 0 } };

        EXPECT_EQ(*result, expected);
    }

    TEST_F(TestCollisionLoader, for_tri_shape_child_node_with_controller_should_return_animated_shape)
    {
        mController.mRecordType = Nif::RC_NiKeyframeController;
        mController.mFlags |= Nif::NiTimeController::Flag_Active;
        copy(mTransform, mNiTriShape.mTransform);
        mNiTriShape.mTransform.mScale = 3;
        mNiTriShape.mParents.push_back(&mNiNode);
        mNiTriShape.mController = Nif::NiTimeControllerPtr(&mController);
        mNiNode.mChildren = Nif::NiAVObjectList{ Nif::NiAVObjectPtr(&mNiTriShape) };
        mNiNode.mTransform.mScale = 4;

        Nif::NIFFile file(testNif);
        file.mRoots.push_back(&mNiNode);
        file.mHash = mHash;

        const auto result = mLoader.load(file);

        auto triangles = std::make_shared<Physics::TriangleMesh>();
        addTriangle(*triangles, osg::Vec3f(0, 0, 0), osg::Vec3f(1, 0, 0), osg::Vec3f(1, 1, 0));
        std::vector<Resource::CollisionChild> shape;
        shape.push_back({ triangles, Misc::Convert::toGlm(mTransformScale4), osg::Vec3f(12, 12, 12) });
        Resource::CollisionShape expected;
        expected.mChildren = std::move(shape);
        expected.mAnimatedShapes = { { -1, 0 } };

        EXPECT_EQ(*result, expected);
    }

    TEST_F(TestCollisionLoader, for_two_tri_shape_children_nodes_where_one_with_controller_should_return_animated_shape)
    {
        mController.mRecordType = Nif::RC_NiKeyframeController;
        mController.mFlags |= Nif::NiTimeController::Flag_Active;
        copy(mTransform, mNiTriShape.mTransform);
        mNiTriShape.mTransform.mScale = 3;
        mNiTriShape.mParents.push_back(&mNiNode);
        copy(mTransform, mNiTriShape2.mTransform);
        mNiTriShape2.mTransform.mScale = 3;
        mNiTriShape2.mParents.push_back(&mNiNode);
        mNiTriShape2.mController = Nif::NiTimeControllerPtr(&mController);
        mNiNode.mChildren = Nif::NiAVObjectList{
            Nif::NiAVObjectPtr(&mNiTriShape),
            Nif::NiAVObjectPtr(&mNiTriShape2),
        };
        mNiNode.mTransform.mScale = 4;

        Nif::NIFFile file(testNif);
        file.mRoots.push_back(&mNiNode);
        file.mHash = mHash;

        const auto result = mLoader.load(file);

        auto triangles = std::make_shared<Physics::TriangleMesh>();
        addTriangle(*triangles, osg::Vec3f(0, 0, 0), osg::Vec3f(1, 0, 0), osg::Vec3f(1, 1, 0));

        auto triangles2 = std::make_shared<Physics::TriangleMesh>();
        addTriangle(*triangles2, osg::Vec3f(0, 0, 1), osg::Vec3f(1, 0, 1), osg::Vec3f(1, 1, 1));

        std::vector<Resource::CollisionChild> shape;
        shape.push_back({ triangles, Misc::Convert::toGlm(mTransformScale4), osg::Vec3f(12, 12, 12) });
        shape.push_back({ triangles2, Misc::Convert::toGlm(mTransformScale4), osg::Vec3f(12, 12, 12) });
        Resource::CollisionShape expected;
        expected.mChildren = std::move(shape);
        expected.mAnimatedShapes = { { -1, 1 } };

        EXPECT_EQ(*result, expected);
    }

    TEST_F(TestCollisionLoader, should_add_static_mesh_to_existing_compound_mesh)
    {
        mNiTriShape.mParents.push_back(&mNiNode);
        mNiNode.mChildren = Nif::NiAVObjectList{ Nif::NiAVObjectPtr(&mNiTriShape) };

        Nif::NIFFile file(xtestNif);
        file.mRoots.push_back(&mNiNode);
        file.mRoots.push_back(&mNiTriShape2);
        file.mHash = mHash;

        const auto result = mLoader.load(file);

        auto triangles = std::make_shared<Physics::TriangleMesh>();
        addTriangle(*triangles, osg::Vec3f(0, 0, 0), osg::Vec3f(1, 0, 0), osg::Vec3f(1, 1, 0));

        auto triangles2 = std::make_shared<Physics::TriangleMesh>();
        addTriangle(*triangles2, osg::Vec3f(0, 0, 1), osg::Vec3f(1, 0, 1), osg::Vec3f(1, 1, 1));

        std::vector<Resource::CollisionChild> compound;
        compound.push_back({ triangles, Misc::Convert::toGlm(osg::Matrixf::identity()), osg::Vec3f(1, 1, 1) });
        compound.push_back({ triangles2, Misc::Convert::toGlm(osg::Matrixf::identity()), osg::Vec3f(1, 1, 1) });

        Resource::CollisionShape expected;
        expected.mChildren = std::move(compound);
        expected.mAnimatedShapes = { { -1, 0 } };

        EXPECT_EQ(*result, expected);
    }

    TEST_F(
        TestCollisionLoader, for_root_avoid_node_and_tri_shape_child_node_should_return_shape_with_null_collision_shape)
    {
        mNiTriShape.mParents.push_back(&mNiNode);
        mNiNode.mChildren = Nif::NiAVObjectList{ Nif::NiAVObjectPtr(&mNiTriShape) };
        mNiNode.mRecordType = Nif::RC_AvoidNode;

        Nif::NIFFile file(testNif);
        file.mRoots.push_back(&mNiNode);
        file.mHash = mHash;

        const auto result = mLoader.load(file);

        auto triangles = std::make_shared<Physics::TriangleMesh>();
        addTriangle(*triangles, osg::Vec3f(0, 0, 0), osg::Vec3f(1, 0, 0), osg::Vec3f(1, 1, 0));

        std::vector<Resource::CollisionChild> compound;
        compound.push_back({ triangles, Misc::Convert::toGlm(osg::Matrixf::identity()), osg::Vec3f(1, 1, 1) });
        Resource::CollisionShape expected;
        expected.mAvoid = std::move(compound);

        EXPECT_EQ(*result, expected);
    }

    TEST_F(TestCollisionLoader, for_tri_shape_child_node_with_empty_data_should_return_shape_with_null_collision_shape)
    {
        mNiTriShape.mData = Nif::NiGeometryDataPtr(nullptr);
        mNiTriShape.mParents.push_back(&mNiNode);
        mNiNode.mChildren = Nif::NiAVObjectList{ Nif::NiAVObjectPtr(&mNiTriShape) };

        Nif::NIFFile file(testNif);
        file.mRoots.push_back(&mNiNode);
        file.mHash = mHash;

        const auto result = mLoader.load(file);

        Resource::CollisionShape expected;

        EXPECT_EQ(*result, expected);
    }

    TEST_F(TestCollisionLoader,
        for_tri_shape_child_node_with_empty_data_triangles_should_return_shape_with_null_collision_shape)
    {
        auto data = static_cast<Nif::NiTriShapeData*>(mNiTriShape.mData.getPtr());
        data->mTriangles.clear();
        mNiTriShape.mParents.push_back(&mNiNode);
        mNiNode.mChildren = Nif::NiAVObjectList{ Nif::NiAVObjectPtr(&mNiTriShape) };

        Nif::NIFFile file(testNif);
        file.mRoots.push_back(&mNiNode);
        file.mHash = mHash;

        const auto result = mLoader.load(file);

        Resource::CollisionShape expected;

        EXPECT_EQ(*result, expected);
    }

    TEST_F(TestCollisionLoader,
        for_root_node_with_extra_data_string_equal_ncc_should_return_shape_with_cameraonly_collision)
    {
        mNiStringExtraData.mData = "NCC__";
        mNiStringExtraData.mRecordType = Nif::RC_NiStringExtraData;
        mNiTriShape.mParents.push_back(&mNiNode);
        mNiNode.mExtra = Nif::ExtraPtr(&mNiStringExtraData);
        mNiNode.mChildren = Nif::NiAVObjectList{ Nif::NiAVObjectPtr(&mNiTriShape) };

        Nif::NIFFile file(testNif);
        file.mRoots.push_back(&mNiNode);
        file.mHash = mHash;

        const auto result = mLoader.load(file);

        auto triangles = std::make_shared<Physics::TriangleMesh>();
        addTriangle(*triangles, osg::Vec3f(0, 0, 0), osg::Vec3f(1, 0, 0), osg::Vec3f(1, 1, 0));
        std::vector<Resource::CollisionChild> compound;
        compound.push_back({ triangles, Misc::Convert::toGlm(osg::Matrixf::identity()), osg::Vec3f(1, 1, 1) });

        Resource::CollisionShape expected;
        expected.mChildren = std::move(compound);

        expected.mVisualCollisionType = Resource::VisualCollisionType::Camera;

        EXPECT_EQ(*result, expected);
    }

    TEST_F(TestCollisionLoader,
        for_root_node_with_not_first_extra_data_string_equal_ncc_should_return_shape_with_cameraonly_collision)
    {
        mNiStringExtraData.mNext = Nif::ExtraPtr(&mNiStringExtraData2);
        mNiStringExtraData2.mData = "NCC__";
        mNiStringExtraData2.mRecordType = Nif::RC_NiStringExtraData;
        mNiTriShape.mParents.push_back(&mNiNode);
        mNiNode.mExtra = Nif::ExtraPtr(&mNiStringExtraData);
        mNiNode.mChildren = Nif::NiAVObjectList{ Nif::NiAVObjectPtr(&mNiTriShape) };

        Nif::NIFFile file(testNif);
        file.mRoots.push_back(&mNiNode);
        file.mHash = mHash;

        const auto result = mLoader.load(file);

        auto triangles = std::make_shared<Physics::TriangleMesh>();
        addTriangle(*triangles, osg::Vec3f(0, 0, 0), osg::Vec3f(1, 0, 0), osg::Vec3f(1, 1, 0));
        std::vector<Resource::CollisionChild> compound;
        compound.push_back({ triangles, Misc::Convert::toGlm(osg::Matrixf::identity()), osg::Vec3f(1, 1, 1) });

        Resource::CollisionShape expected;
        expected.mChildren = std::move(compound);
        expected.mVisualCollisionType = Resource::VisualCollisionType::Camera;

        EXPECT_EQ(*result, expected);
    }

    TEST_F(
        TestCollisionLoader, for_root_node_with_extra_data_string_starting_with_nc_should_return_shape_with_nocollision)
    {
        mNiStringExtraData.mData = "NC___";
        mNiStringExtraData.mRecordType = Nif::RC_NiStringExtraData;
        mNiTriShape.mParents.push_back(&mNiNode);
        mNiNode.mExtra = Nif::ExtraPtr(&mNiStringExtraData);
        mNiNode.mChildren = Nif::NiAVObjectList{ Nif::NiAVObjectPtr(&mNiTriShape) };

        Nif::NIFFile file(testNif);
        file.mRoots.push_back(&mNiNode);
        file.mHash = mHash;

        const auto result = mLoader.load(file);

        auto triangles = std::make_shared<Physics::TriangleMesh>();
        addTriangle(*triangles, osg::Vec3f(0, 0, 0), osg::Vec3f(1, 0, 0), osg::Vec3f(1, 1, 0));
        std::vector<Resource::CollisionChild> compound;
        compound.push_back({ triangles, Misc::Convert::toGlm(osg::Matrixf::identity()), osg::Vec3f(1, 1, 1) });

        Resource::CollisionShape expected;
        expected.mChildren = std::move(compound);
        expected.mVisualCollisionType = Resource::VisualCollisionType::Default;

        EXPECT_EQ(*result, expected);
    }

    TEST_F(TestCollisionLoader,
        for_root_node_with_not_first_extra_data_string_starting_with_nc_should_return_shape_with_nocollision)
    {
        mNiStringExtraData.mNext = Nif::ExtraPtr(&mNiStringExtraData2);
        mNiStringExtraData2.mData = "NC___";
        mNiStringExtraData2.mRecordType = Nif::RC_NiStringExtraData;
        mNiTriShape.mParents.push_back(&mNiNode);
        mNiNode.mExtra = Nif::ExtraPtr(&mNiStringExtraData);
        mNiNode.mChildren = Nif::NiAVObjectList{ Nif::NiAVObjectPtr(&mNiTriShape) };

        Nif::NIFFile file(testNif);
        file.mRoots.push_back(&mNiNode);
        file.mHash = mHash;

        const auto result = mLoader.load(file);

        auto triangles = std::make_shared<Physics::TriangleMesh>();
        addTriangle(*triangles, osg::Vec3f(0, 0, 0), osg::Vec3f(1, 0, 0), osg::Vec3f(1, 1, 0));
        std::vector<Resource::CollisionChild> compound;
        compound.push_back({ triangles, Misc::Convert::toGlm(osg::Matrixf::identity()), osg::Vec3f(1, 1, 1) });

        Resource::CollisionShape expected;
        expected.mChildren = std::move(compound);
        expected.mVisualCollisionType = Resource::VisualCollisionType::Default;

        EXPECT_EQ(*result, expected);
    }

    TEST_F(TestCollisionLoader, for_tri_shape_child_node_with_extra_data_string_should_ignore_extra_data)
    {
        mNiStringExtraData.mData = "NC___";
        mNiStringExtraData.mRecordType = Nif::RC_NiStringExtraData;
        mNiTriShape.mExtra = Nif::ExtraPtr(&mNiStringExtraData);
        mNiTriShape.mParents.push_back(&mNiNode);
        mNiNode.mChildren = Nif::NiAVObjectList{ Nif::NiAVObjectPtr(&mNiTriShape) };

        Nif::NIFFile file(testNif);
        file.mRoots.push_back(&mNiNode);
        file.mHash = mHash;

        const auto result = mLoader.load(file);

        auto triangles = std::make_shared<Physics::TriangleMesh>();
        addTriangle(*triangles, osg::Vec3f(0, 0, 0), osg::Vec3f(1, 0, 0), osg::Vec3f(1, 1, 0));
        std::vector<Resource::CollisionChild> compound;
        compound.push_back({ triangles, Misc::Convert::toGlm(osg::Matrixf::identity()), osg::Vec3f(1, 1, 1) });

        Resource::CollisionShape expected;
        expected.mChildren = std::move(compound);

        EXPECT_EQ(*result, expected);
    }

    TEST_F(TestCollisionLoader, for_empty_root_collision_node_without_nc_should_return_shape_with_cameraonly_collision)
    {
        Nif::NiTriShape niTriShape;
        Nif::NiNode emptyCollisionNode;
        init(niTriShape);
        init(emptyCollisionNode);

        niTriShape.mData = Nif::NiGeometryDataPtr(&mNiTriShapeData);
        niTriShape.mParents.push_back(&mNiNode);

        emptyCollisionNode.mRecordType = Nif::RC_RootCollisionNode;
        emptyCollisionNode.mParents.push_back(&mNiNode);

        mNiNode.mChildren
            = Nif::NiAVObjectList{ Nif::NiAVObjectPtr(&niTriShape), Nif::NiAVObjectPtr(&emptyCollisionNode) };

        Nif::NIFFile file(testNif);
        file.mRoots.push_back(&mNiNode);
        file.mHash = mHash;

        const auto result = mLoader.load(file);

        auto triangles = std::make_shared<Physics::TriangleMesh>();
        addTriangle(*triangles, osg::Vec3f(0, 0, 0), osg::Vec3f(1, 0, 0), osg::Vec3f(1, 1, 0));
        std::vector<Resource::CollisionChild> compound;
        compound.push_back({ triangles, Misc::Convert::toGlm(osg::Matrixf::identity()), osg::Vec3f(1, 1, 1) });

        Resource::CollisionShape expected;
        expected.mChildren = std::move(compound);
        expected.mVisualCollisionType = Resource::VisualCollisionType::Camera;

        EXPECT_EQ(*result, expected);
    }

    TEST_F(TestCollisionLoader, bsx_editor_marker_flag_disables_collision_for_markers)
    {
        mNiTriShape.mParents.push_back(&mNiNode);
        mNiTriShape.mName = "EditorMarker";
        mNiIntegerExtraData.mData = 34; // BSXFlags "has collision" | "editor marker"
        mNiIntegerExtraData.mRecordType = Nif::RC_BSXFlags;
        mNiNode.mExtraList.push_back(Nif::ExtraPtr(&mNiIntegerExtraData));
        mNiNode.mChildren = Nif::NiAVObjectList{ Nif::NiAVObjectPtr(&mNiTriShape) };

        Nif::NIFFile file(testNif);
        file.mRoots.push_back(&mNiNode);
        file.mHash = mHash;
        file.mVersion = Nif::NIFStream::generateVersion(10, 0, 1, 0);

        const auto result = mLoader.load(file);

        Resource::CollisionShape expected;

        EXPECT_EQ(*result, expected);
    }

    TEST_F(TestCollisionLoader, mrk_editor_marker_flag_disables_collision_for_markers)
    {
        mNiTriShape.mParents.push_back(&mNiNode);
        mNiTriShape.mName = "Tri EditorMarker";
        mNiStringExtraData.mData = "MRK";
        mNiStringExtraData.mRecordType = Nif::RC_NiStringExtraData;
        mNiNode.mExtra = Nif::ExtraPtr(&mNiStringExtraData);
        mNiNode.mChildren = Nif::NiAVObjectList{ Nif::NiAVObjectPtr(&mNiTriShape) };

        Nif::NIFFile file(testNif);
        file.mRoots.push_back(&mNiNode);
        file.mHash = mHash;

        const auto result = mLoader.load(file);

        Resource::CollisionShape expected;

        EXPECT_EQ(*result, expected);
    }

    TEST_F(TestCollisionLoader, for_tri_strips_root_node_should_return_static_shape)
    {
        Nif::NIFFile file(testNif);
        file.mRoots.push_back(&mNiTriStrips);
        file.mHash = mHash;

        const auto result = mLoader.load(file);

        auto triangles = std::make_shared<Physics::TriangleMesh>();
        addTriangle(*triangles, osg::Vec3f(0, 0, 0), osg::Vec3f(1, 0, 0), osg::Vec3f(1, 1, 0));
        addTriangle(*triangles, osg::Vec3f(1, 0, 0), osg::Vec3f(0, 1, 0), osg::Vec3f(1, 1, 0));
        std::vector<Resource::CollisionChild> compound;
        compound.push_back({ triangles, Misc::Convert::toGlm(osg::Matrixf::identity()), osg::Vec3f(1, 1, 1) });

        Resource::CollisionShape expected;
        expected.mChildren = std::move(compound);

        EXPECT_EQ(*result, expected);
    }

    TEST_F(TestCollisionLoader, should_ignore_tri_strips_data_with_empty_strips)
    {
        mNiTriStripsData.mStrips.clear();

        Nif::NIFFile file(testNif);
        file.mRoots.push_back(&mNiTriStrips);
        file.mHash = mHash;

        const auto result = mLoader.load(file);

        const Resource::CollisionShape expected;

        EXPECT_EQ(*result, expected);
    }

    TEST_F(TestCollisionLoader, for_static_mesh_should_ignore_tri_strips_data_with_less_than_3_strips)
    {
        mNiTriStripsData.mStrips.front() = { 0, 1 };

        Nif::NIFFile file(testNif);
        file.mRoots.push_back(&mNiTriStrips);
        file.mHash = mHash;

        const auto result = mLoader.load(file);

        const Resource::CollisionShape expected;

        EXPECT_EQ(*result, expected);
    }

    TEST_F(TestCollisionLoader, for_avoid_collision_mesh_should_ignore_tri_strips_data_with_less_than_3_strips)
    {
        mNiTriShape.mParents.push_back(&mNiNode);
        mNiNode.mChildren = Nif::NiAVObjectList{ Nif::NiAVObjectPtr(&mNiTriShape) };
        mNiNode.mRecordType = Nif::RC_AvoidNode;
        mNiTriStripsData.mStrips.front() = { 0, 1 };

        Nif::NIFFile file(testNif);
        file.mRoots.push_back(&mNiTriStrips);
        file.mHash = mHash;

        const auto result = mLoader.load(file);

        const Resource::CollisionShape expected;

        EXPECT_EQ(*result, expected);
    }

    TEST_F(TestCollisionLoader, for_animated_mesh_should_ignore_tri_strips_data_with_less_than_3_strips)
    {
        mNiTriStripsData.mStrips.front() = { 0, 1 };
        mNiTriStrips.mParents.push_back(&mNiNode);
        mNiNode.mChildren = Nif::NiAVObjectList{ Nif::NiAVObjectPtr(&mNiTriStrips) };

        Nif::NIFFile file(xtestNif);
        file.mRoots.push_back(&mNiNode);
        file.mHash = mHash;

        const auto result = mLoader.load(file);

        const Resource::CollisionShape expected;

        EXPECT_EQ(*result, expected);
    }

    TEST_F(TestCollisionLoader, should_not_add_static_mesh_with_no_triangles_to_compound_shape)
    {
        mNiTriStripsData.mStrips.front() = { 0, 1 };
        mNiTriShape.mParents.push_back(&mNiNode);
        mNiNode.mChildren = Nif::NiAVObjectList{ Nif::NiAVObjectPtr(&mNiTriShape) };

        Nif::NIFFile file(xtestNif);
        file.mRoots.push_back(&mNiNode);
        file.mRoots.push_back(&mNiTriStrips);
        file.mHash = mHash;

        const auto result = mLoader.load(file);

        auto triangles = std::make_shared<Physics::TriangleMesh>();
        addTriangle(*triangles, osg::Vec3f(0, 0, 0), osg::Vec3f(1, 0, 0), osg::Vec3f(1, 1, 0));
        std::vector<Resource::CollisionChild> compound;
        compound.push_back({ triangles, Misc::Convert::toGlm(osg::Matrixf::identity()), osg::Vec3f(1, 1, 1) });

        Resource::CollisionShape expected;
        expected.mChildren = std::move(compound);
        expected.mAnimatedShapes = { { -1, 0 } };

        EXPECT_EQ(*result, expected);
    }

    TEST_F(TestCollisionLoader, should_handle_node_with_multiple_parents)
    {
        copy(mTransform, mNiTriShape.mTransform);
        mNiTriShape.mTransform.mScale = 4;
        mNiTriShape.mParents = { &mNiNode, &mNiNode2 };
        mNiNode.mChildren = Nif::NiAVObjectList{ Nif::NiAVObjectPtr(&mNiTriShape) };
        mNiNode.mTransform.mScale = 2;
        mNiNode2.mChildren = Nif::NiAVObjectList{ Nif::NiAVObjectPtr(&mNiTriShape) };
        mNiNode2.mTransform.mScale = 3;

        Nif::NIFFile file(xtestNif);
        file.mRoots.push_back(&mNiNode);
        file.mRoots.push_back(&mNiNode2);
        file.mHash = mHash;

        const auto result = mLoader.load(file);

        auto triangles1 = std::make_shared<Physics::TriangleMesh>();
        addTriangle(*triangles1, osg::Vec3f(0, 0, 0), osg::Vec3f(1, 0, 0), osg::Vec3f(1, 1, 0));
        auto triangles2 = std::make_shared<Physics::TriangleMesh>();
        addTriangle(*triangles2, osg::Vec3f(0, 0, 0), osg::Vec3f(1, 0, 0), osg::Vec3f(1, 1, 0));
        std::vector<Resource::CollisionChild> shape;
        shape.push_back({ triangles1, Misc::Convert::toGlm(mTransformScale2), osg::Vec3f(8, 8, 8) });
        shape.push_back({ triangles2, Misc::Convert::toGlm(mTransformScale3), osg::Vec3f(12, 12, 12) });
        Resource::CollisionShape expected;
        expected.mChildren = std::move(shape);
        expected.mAnimatedShapes = { { -1, 0 } };

        EXPECT_EQ(*result, expected);
    }

    TEST_F(TestCollisionLoader, dont_assign_invalid_bounding_box_extents)
    {
        copy(mTransform, mNiTriShape.mTransform);
        mNiTriShape.mTransform.mScale = 10;
        mNiTriShape.mParents.push_back(&mNiNode);

        mNiTriShape2.mName = "Bounding Box";
        mNiTriShape2.mBounds.mType = Nif::BoundingVolume::Type::BOX_BV;
        mNiTriShape2.mBounds.mBox.mExtents = osg::Vec3f(-1, -2, -3);
        mNiTriShape2.mParents.push_back(&mNiNode);

        mNiNode.mChildren = Nif::NiAVObjectList{ Nif::NiAVObjectPtr(&mNiTriShape), Nif::NiAVObjectPtr(&mNiTriShape2) };

        Nif::NIFFile file(testNif);
        file.mRoots.push_back(&mNiNode);

        const auto result = mLoader.load(file);

        const bool extentsUnassigned
            = std::ranges::all_of(result->mCollisionBox.mExtents._v, [](float extent) { return extent == 0.f; });

        EXPECT_EQ(extentsUnassigned, true);
    }

    TEST_F(TestCollisionLoader, no_rcn_flag_with_immediate_rcn_uses_rcn_for_collision)
    {
        Nif::NiNode rcn;
        init(rcn);
        rcn.mRecordType = Nif::RC_RootCollisionNode;

        mNiTriShape.mParents.push_back(&mNiNode);
        rcn.mParents.push_back(&mNiNode);
        mNiTriShape2.mParents.push_back(&rcn);

        mNiNode.mChildren = Nif::NiAVObjectList{ Nif::NiAVObjectPtr(&mNiTriShape), Nif::NiAVObjectPtr(&rcn) };
        rcn.mChildren = Nif::NiAVObjectList{ Nif::NiAVObjectPtr(&mNiTriShape2) };

        Nif::NIFFile file(testNif);
        file.mRoots.push_back(&mNiNode);
        file.mHash = mHash;

        const auto result = mLoader.load(file);

        auto triangles = std::make_shared<Physics::TriangleMesh>();
        addTriangle(*triangles, osg::Vec3f(0, 0, 1), osg::Vec3f(1, 0, 1), osg::Vec3f(1, 1, 1));
        std::vector<Resource::CollisionChild> compound;
        compound.push_back({ triangles, Misc::Convert::toGlm(osg::Matrixf::identity()), osg::Vec3f(1, 1, 1) });

        Resource::CollisionShape expected;
        expected.mChildren = std::move(compound);

        EXPECT_EQ(*result, expected);
    }

    TEST_F(TestCollisionLoader, no_rcn_flag_with_nested_rcn_ignores_rcn_and_uses_all_for_collision)
    {
        Nif::NiNode rcn;
        init(rcn);
        rcn.mRecordType = Nif::RC_RootCollisionNode;

        mNiTriShape.mParents.push_back(&mNiNode);
        mNiNode2.mParents.push_back(&mNiNode);
        rcn.mParents.push_back(&mNiNode2);
        mNiTriShape2.mParents.push_back(&rcn);

        mNiNode.mChildren = Nif::NiAVObjectList{ Nif::NiAVObjectPtr(&mNiTriShape), Nif::NiAVObjectPtr(&mNiNode2) };
        mNiNode2.mChildren = Nif::NiAVObjectList{ Nif::NiAVObjectPtr(&rcn) };
        rcn.mChildren = Nif::NiAVObjectList{ Nif::NiAVObjectPtr(&mNiTriShape2) };

        Nif::NIFFile file(testNif);
        file.mRoots.push_back(&mNiNode);
        file.mHash = mHash;

        const auto result = mLoader.load(file);

        auto triangles1 = std::make_shared<Physics::TriangleMesh>();
        addTriangle(*triangles1, osg::Vec3f(0, 0, 0), osg::Vec3f(1, 0, 0), osg::Vec3f(1, 1, 0));

        auto triangles2 = std::make_shared<Physics::TriangleMesh>();
        addTriangle(*triangles2, osg::Vec3f(0, 0, 1), osg::Vec3f(1, 0, 1), osg::Vec3f(1, 1, 1));

        std::vector<Resource::CollisionChild> compound;
        compound.push_back({ triangles1, Misc::Convert::toGlm(osg::Matrixf::identity()), osg::Vec3f(1, 1, 1) });
        compound.push_back({ triangles2, Misc::Convert::toGlm(osg::Matrixf::identity()), osg::Vec3f(1, 1, 1) });

        Resource::CollisionShape expected;
        expected.mChildren = std::move(compound);

        EXPECT_EQ(*result, expected);
    }

    TEST_F(TestCollisionLoader, rcn_flag_with_nested_rcn_uses_nested_rcn_for_collision)
    {
        Nif::NiNode rcn;
        init(rcn);
        rcn.mRecordType = Nif::RC_RootCollisionNode;

        mNiStringExtraData.mData = "RCN";
        mNiStringExtraData.mRecordType = Nif::RC_NiStringExtraData;
        mNiNode.mExtra = Nif::ExtraPtr(&mNiStringExtraData);

        mNiTriShape.mParents.push_back(&mNiNode);
        mNiNode2.mParents.push_back(&mNiNode);
        rcn.mParents.push_back(&mNiNode2);
        mNiTriShape2.mParents.push_back(&rcn);

        mNiNode.mChildren = Nif::NiAVObjectList{ Nif::NiAVObjectPtr(&mNiTriShape), Nif::NiAVObjectPtr(&mNiNode2) };
        mNiNode2.mChildren = Nif::NiAVObjectList{ Nif::NiAVObjectPtr(&rcn) };
        rcn.mChildren = Nif::NiAVObjectList{ Nif::NiAVObjectPtr(&mNiTriShape2) };

        Nif::NIFFile file(testNif);
        file.mRoots.push_back(&mNiNode);
        file.mHash = mHash;

        const auto result = mLoader.load(file);

        auto triangles = std::make_shared<Physics::TriangleMesh>();
        addTriangle(*triangles, osg::Vec3f(0, 0, 1), osg::Vec3f(1, 0, 1), osg::Vec3f(1, 1, 1));
        std::vector<Resource::CollisionChild> compound;
        compound.push_back({ triangles, Misc::Convert::toGlm(osg::Matrixf::identity()), osg::Vec3f(1, 1, 1) });

        Resource::CollisionShape expected;
        expected.mChildren = std::move(compound);

        EXPECT_EQ(*result, expected);
    }

    TEST_F(TestCollisionLoader, rcn_flag_with_multiple_nested_rcns_uses_last_rcn)
    {
        Nif::NiNode rcn1;
        init(rcn1);
        rcn1.mRecordType = Nif::RC_RootCollisionNode;

        Nif::NiNode rcn2;
        init(rcn2);
        rcn2.mRecordType = Nif::RC_RootCollisionNode;

        mNiStringExtraData.mData = "RCN";
        mNiStringExtraData.mRecordType = Nif::RC_NiStringExtraData;
        mNiNode.mExtra = Nif::ExtraPtr(&mNiStringExtraData);

        mNiNode2.mParents.push_back(&mNiNode);
        mNiNode3.mParents.push_back(&mNiNode);

        rcn1.mParents.push_back(&mNiNode2);
        mNiTriShape.mParents.push_back(&rcn1);

        rcn2.mParents.push_back(&mNiNode3);
        mNiTriShape2.mParents.push_back(&rcn2);

        mNiNode.mChildren = Nif::NiAVObjectList{ Nif::NiAVObjectPtr(&mNiNode2), Nif::NiAVObjectPtr(&mNiNode3) };
        mNiNode2.mChildren = Nif::NiAVObjectList{ Nif::NiAVObjectPtr(&rcn1) };
        mNiNode3.mChildren = Nif::NiAVObjectList{ Nif::NiAVObjectPtr(&rcn2) };
        rcn1.mChildren = Nif::NiAVObjectList{ Nif::NiAVObjectPtr(&mNiTriShape) };
        rcn2.mChildren = Nif::NiAVObjectList{ Nif::NiAVObjectPtr(&mNiTriShape2) };

        Nif::NIFFile file(testNif);
        file.mRoots.push_back(&mNiNode);
        file.mHash = mHash;

        const auto result = mLoader.load(file);

        auto triangles = std::make_shared<Physics::TriangleMesh>();
        addTriangle(*triangles, osg::Vec3f(0, 0, 1), osg::Vec3f(1, 0, 1), osg::Vec3f(1, 1, 1));
        std::vector<Resource::CollisionChild> compound;
        compound.push_back({ triangles, Misc::Convert::toGlm(osg::Matrixf::identity()), osg::Vec3f(1, 1, 1) });

        Resource::CollisionShape expected;
        expected.mChildren = std::move(compound);

        EXPECT_EQ(*result, expected);
    }
}
