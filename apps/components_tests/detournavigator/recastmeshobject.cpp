#include "geometry.hpp"
#include <components/misc/convert.hpp>
#include <components/misc/vector.hpp>
#include <glm/gtc/matrix_transform.hpp>

#include <components/detournavigator/recastmeshobject.hpp>
#include <components/misc/convert.hpp>

#include <gtest/gtest.h>

namespace
{
    using namespace testing;
    using namespace DetourNavigator;
    using namespace DetourNavigator::Tests;

    struct DetourNavigatorRecastMeshObjectTest : Test
    {
        GeometryFixture mBoxShapeImpl{ Misc::Vec3d(1, 2, 3) };
        const ObjectTransform mObjectTransform{ ESM::Position{ { 1, 2, 3 }, { 1, 2, 3 } }, 0.5f };
        CollisionShape mBoxShape{ mBoxShapeImpl.view(), mObjectTransform };
        GeometryFixture mCompoundShapeImpl{};
        CollisionShape mCompoundShape{ mCompoundShapeImpl.view(), mObjectTransform };
        glm::dmat4 mTransform{ glm::translate(glm::dmat4(1), glm::dvec3(1, 2, 3))
            * glm::mat4_cast(Misc::Convert::makeRotation(mObjectTransform.mPosition).value()) };

        DetourNavigatorRecastMeshObjectTest() { mCompoundShapeImpl.add(mTransform, mBoxShapeImpl); }
    };

    TEST_F(DetourNavigatorRecastMeshObjectTest, constructed_object_should_have_shape_and_transform)
    {
        const RecastMeshObject object(mBoxShape, mTransform, AreaType_ground);
        EXPECT_EQ(object.getShape().mIdentity, std::addressof(mBoxShapeImpl));
        EXPECT_EQ(object.getTransform(), mTransform);
    }

    TEST_F(DetourNavigatorRecastMeshObjectTest, update_with_same_transform_for_not_compound_shape_should_return_false)
    {
        RecastMeshObject object(mBoxShape, mTransform, AreaType_ground);
        EXPECT_FALSE(object.update(mTransform, AreaType_ground));
    }

    TEST_F(DetourNavigatorRecastMeshObjectTest, update_with_different_transform_should_return_true)
    {
        RecastMeshObject object(mBoxShape, mTransform, AreaType_ground);
        EXPECT_TRUE(object.update(glm::dmat4(1.), AreaType_ground));
    }

    TEST_F(DetourNavigatorRecastMeshObjectTest, update_with_different_flags_should_return_true)
    {
        RecastMeshObject object(mBoxShape, mTransform, AreaType_ground);
        EXPECT_TRUE(object.update(mTransform, AreaType_null));
    }

    TEST_F(DetourNavigatorRecastMeshObjectTest,
        update_for_compound_shape_with_same_transform_and_not_changed_child_transform_should_return_false)
    {
        RecastMeshObject object(mCompoundShape, mTransform, AreaType_ground);
        EXPECT_FALSE(object.update(mTransform, AreaType_ground));
    }

    TEST_F(DetourNavigatorRecastMeshObjectTest,
        update_for_compound_shape_with_same_transform_and_changed_child_transform_should_return_true)
    {
        RecastMeshObject object(mCompoundShape, mTransform, AreaType_ground);
        mCompoundShapeImpl.mSource->mChildren.at(0).mTransform = (glm::dmat4(1.));
        EXPECT_TRUE(object.update(mTransform, AreaType_ground));
    }

    TEST_F(DetourNavigatorRecastMeshObjectTest, repeated_update_for_compound_shape_without_changes_should_return_false)
    {
        RecastMeshObject object(mCompoundShape, mTransform, AreaType_ground);
        mCompoundShapeImpl.mSource->mChildren.at(0).mTransform = (glm::dmat4(1.));
        object.update(mTransform, AreaType_ground);
        EXPECT_FALSE(object.update(mTransform, AreaType_ground));
    }

    TEST_F(DetourNavigatorRecastMeshObjectTest, update_for_changed_local_scaling_should_return_true)
    {
        RecastMeshObject object(mBoxShape, mTransform, AreaType_ground);
        mBoxShapeImpl.setScale(Misc::Vec3d(2, 2, 2));
        EXPECT_TRUE(object.update(mTransform, AreaType_ground));
    }
}
