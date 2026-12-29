#ifndef NUMIDIUM_TESTS_NAVIGATION_GEOMETRY_HPP
#define NUMIDIUM_TESTS_NAVIGATION_GEOMETRY_HPP

#include <components/misc/convert.hpp>
#include <components/misc/vector.hpp>
#include <glm/gtc/matrix_transform.hpp>

#include <components/resource/collisionshapeinstance.hpp>

namespace DetourNavigator::Tests
{
    // Keep the test inputs in model space. Recast consumes the indexed faces and placement separately.
    struct TestMesh : Physics::TriangleMesh
    {
        void addTriangle(Misc::Vec3f a, Misc::Vec3f b, Misc::Vec3f c)
        {
            const auto base = static_cast<unsigned>(mVertices.size());
            mVertices.insert(mVertices.end(), { a, b, c });
            mTriangles.push_back({ base, base + 1, base + 2 });
        }
    };

    struct GeometryFixture
    {
        std::shared_ptr<Resource::CollisionShape> mSource = std::make_shared<Resource::CollisionShape>();

        GeometryFixture() = default;
        explicit GeometryFixture(const TestMesh& mesh)
        {
            mSource->mChildren.push_back({ std::make_shared<TestMesh>(mesh) });
        }

        explicit GeometryFixture(Misc::Vec3f half)
        {
            auto mesh = std::make_shared<TestMesh>();
            for (int i = 0; i < 8; ++i)
                mesh->mVertices.emplace_back(
                    i & 1 ? -half.x() : half.x(), i & 2 ? -half.y() : half.y(), i & 4 ? -half.z() : half.z());
            // The importer uses the opposite winding to Recast.
            mesh->mTriangles = { { 3, 2, 0 }, { 0, 1, 3 }, { 6, 4, 0 }, { 0, 2, 6 }, { 5, 1, 0 }, { 0, 4, 5 },
                { 1, 5, 7 }, { 7, 3, 1 }, { 2, 3, 7 }, { 7, 6, 2 }, { 4, 6, 7 }, { 7, 5, 4 } };
            mSource->mChildren.push_back({ mesh });
        }

        template <class T>
        GeometryFixture(int side, const T* heights, double midpoint)
        {
            auto mesh = std::make_shared<TestMesh>();
            const float half = (side - 1) * 0.5f;
            for (int y = 0; y < side; ++y)
                for (int x = 0; x < side; ++x)
                {
                    const auto i = static_cast<unsigned>(y * side + x);
                    mesh->mVertices.emplace_back(x - half, y - half, static_cast<float>(heights[i] - midpoint));
                    if (x + 1 < side && y + 1 < side)
                    {
                        mesh->mTriangles.push_back({ i + 1, i + side, i });
                        mesh->mTriangles.push_back({ i + side + 1, i + side, i + 1 });
                    }
                }
            mSource->mChildren.push_back({ mesh });
        }

        void add(const glm::dmat4& pose, const GeometryFixture& geometry)
        {
            auto child = geometry.mSource->mChildren.at(0);
            child.mTransform = glm::mat4(pose);
            mSource->mChildren.push_back(child);
        }

        void setScale(Misc::Vec3f scale) { mSource->mChildren.at(0).mScale = scale; }

        Physics::NavigationShape view(bool avoid = false) const
        {
            Physics::NavigationShape result;
            result.mIdentity = avoid ? static_cast<const void*>(&mSource->mAvoid) : this;
            result.mSource = mSource;
            result.mAvoid = avoid;
            result.mParts = [source = mSource, avoid] {
                Physics::NavigationShape::Parts parts{ { {}, { 1, 1, 1 } } };
                for (const auto& child : avoid ? source->mAvoid : source->mChildren)
                    parts.push_back({ glm::dmat4(child.mTransform), Misc::Vec3d(child.mScale) });
                return parts;
            };
            result.mBounds = [source = mSource, avoid](const glm::dmat4& pose) {
                return Resource::CollisionShapeInstance(source).bounds(pose, avoid);
            };
            return result;
        }

        Physics::NavigationInstance instance() const
        {
            Physics::NavigationInstance result;
            result.mSolid = view();
            if (!mSource->mAvoid.empty())
                result.mAvoid = view(true);
            return result;
        }
    };
}
#endif
