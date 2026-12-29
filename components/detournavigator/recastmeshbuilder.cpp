#include "recastmeshbuilder.hpp"
#include <components/misc/bounds.hpp>
#include <glm/mat4x4.hpp>

#include <components/misc/convert.hpp>

#include "exceptions.hpp"
#include <memory>

#include "heightfieldshape.hpp"
#include <algorithm>
#include <array>
#include <cassert>
#include <cmath>
#include <sstream>
#include <vector>

namespace DetourNavigator
{
    namespace
    {
        // Authored compounds may combine indexed meshes and analytic collision.
        // Keep boxes exact and conservatively bound curved and convex obstacles
        // in their own coordinate system before applying the placement transform.
        Physics::TriangleMesh navigationPrimitive(const Resource::CollisionChild::Shape& shape)
        {
            if (const auto* terrain = std::get_if<Resource::Heightfield>(&shape))
                return terrain->triangulate();
            Misc::Boundsf bounds;
            if (const auto* hull = std::get_if<Resource::ConvexHull>(&shape))
            {
                for (const auto& vertex : hull->mVertices)
                    bounds.expandBy(Misc::Convert::fromGlm(vertex));
            }
            else
            {
                Misc::Vec3f half;
                if (const auto* box = std::get_if<Physics::Box>(&shape))
                    half.set(box->mHalfExtents.mX, box->mHalfExtents.mY, box->mHalfExtents.mZ);
                else if (const auto* sphere = std::get_if<Physics::Sphere>(&shape))
                    half.set(sphere->mRadius, sphere->mRadius, sphere->mRadius);
                else if (const auto* capsule = std::get_if<Physics::Capsule>(&shape))
                    half.set(capsule->mRadius, capsule->mRadius, capsule->mHeight / 2);
                else if (const auto* cylinder = std::get_if<Physics::Cylinder>(&shape))
                    half.set(cylinder->mRadius, cylinder->mRadius, cylinder->mHeight / 2);
                else
                    throw InvalidArgument("Missing navigation mesh");
                bounds.set(-half, half);
            }
            if (!bounds.valid())
                throw InvalidArgument("Empty navigation hull");
            Physics::TriangleMesh result;
            for (unsigned i = 0; i < 8; ++i)
                result.mVertices.push_back(bounds.corner(i));
            result.mTriangles = { { 0, 2, 3 }, { 3, 1, 0 }, { 0, 4, 6 }, { 6, 2, 0 }, { 0, 1, 5 }, { 5, 4, 0 },
                { 7, 5, 1 }, { 1, 3, 7 }, { 7, 3, 2 }, { 2, 6, 7 }, { 7, 6, 4 }, { 4, 5, 7 } };
            return result;
        }

        float getHeightfieldScale(int cellSize, std::size_t dataSize)
        {
            return static_cast<float>(cellSize) / (dataSize - 1);
        }

        bool isNan(const RecastMeshTriangle& triangle)
        {
            for (std::size_t i = 0; i < 3; ++i)
                if (std::isnan(triangle.mVertices[i].x()) || std::isnan(triangle.mVertices[i].y())
                    || std::isnan(triangle.mVertices[i].z()))
                    return true;
            return false;
        }
    }

    Mesh makeMesh(std::vector<RecastMeshTriangle>&& triangles, const Misc::Vec3f& shift)
    {
        std::vector<Misc::Vec3f> uniqueVertices;
        uniqueVertices.reserve(3 * triangles.size());

        for (const RecastMeshTriangle& triangle : triangles)
            for (const Misc::Vec3f& vertex : triangle.mVertices)
                uniqueVertices.push_back(vertex);

        std::sort(uniqueVertices.begin(), uniqueVertices.end());
        uniqueVertices.erase(std::unique(uniqueVertices.begin(), uniqueVertices.end()), uniqueVertices.end());

        std::vector<int> indices;
        indices.reserve(3 * triangles.size());
        std::vector<AreaType> areaTypes;
        areaTypes.reserve(triangles.size());

        for (const RecastMeshTriangle& triangle : triangles)
        {
            areaTypes.push_back(triangle.mAreaType);

            for (const Misc::Vec3f& vertex : triangle.mVertices)
            {
                const auto it = std::lower_bound(uniqueVertices.begin(), uniqueVertices.end(), vertex);
                assert(it != uniqueVertices.end());
                assert(*it == vertex);
                indices.push_back(static_cast<int>(it - uniqueVertices.begin()));
            }
        }

        triangles.clear();

        std::vector<float> vertices;
        vertices.reserve(3 * uniqueVertices.size());

        for (const Misc::Vec3f& vertex : uniqueVertices)
        {
            vertices.push_back(vertex.x() + shift.x());
            vertices.push_back(vertex.y() + shift.y());
            vertices.push_back(vertex.z() + shift.z());
        }

        return Mesh(std::move(indices), std::move(vertices), std::move(areaTypes));
    }

    Mesh makeMesh(const Heightfield& heightfield)
    {
        // Preserve Recast's original fixed diagonal and winding. The collision paths have separate policies.
        const std::size_t rows = heightfield.mLength;
        if (rows == 0 || heightfield.mHeights.size() % rows != 0 || heightfield.mOriginalSize < 2)
            throw InvalidArgument("Invalid navigation heightfield dimensions");
        const std::size_t columns = heightfield.mHeights.size() / rows;
        if (columns < 2 || rows < 2)
            return makeMesh(std::vector<RecastMeshTriangle>{});
        const float scale = getHeightfieldScale(heightfield.mCellSize, heightfield.mOriginalSize);
        const double halfX = (columns - 1) * 0.5;
        const double halfY = (rows - 1) * 0.5;
        const double centerZ = (double(heightfield.mMinHeight) + heightfield.mMaxHeight) * 0.5;
        const auto vertex = [&](std::size_t x, std::size_t y) {
            return Misc::Vec3f(static_cast<float>((x - halfX) * scale), static_cast<float>((y - halfY) * scale),
                static_cast<float>(heightfield.mHeights[x + y * columns] - centerZ));
        };
        std::vector<RecastMeshTriangle> triangles;
        triangles.reserve(2 * (columns - 1) * (rows - 1));
        for (std::size_t y = 0; y + 1 < rows; ++y)
            for (std::size_t x = 0; x + 1 < columns; ++x)
            {
                const auto a = vertex(x, y);
                const auto b = vertex(x + 1, y);
                const auto c = vertex(x + 1, y + 1);
                const auto d = vertex(x, y + 1);
                triangles.push_back({ AreaType_ground, { a, d, b } });
                triangles.push_back({ AreaType_ground, { b, d, c } });
            }
        const Misc::Vec2f tileShift = Misc::Vec2f(heightfield.mMinX, heightfield.mMinY) * scale;
        const Misc::Vec2f localShift
            = Misc::Vec2f(static_cast<float>(halfX * scale), static_cast<float>(halfY * scale)) + tileShift;
        const float cellSize = static_cast<float>(heightfield.mCellSize);
        const Misc::Vec3f cellShift(heightfield.mCellPosition.x() * cellSize, heightfield.mCellPosition.y() * cellSize,
            (heightfield.mMinHeight + heightfield.mMaxHeight) * 0.5f);
        return makeMesh(std::move(triangles), cellShift + Misc::Vec3f(localShift.x(), localShift.y(), 0));
    }

    RecastMeshBuilder::RecastMeshBuilder(const TileBounds& bounds) noexcept
        : mBounds(bounds)
    {
    }

    void RecastMeshBuilder::addObject(const Physics::NavigationShape& shape, const glm::dmat4& transform,
        AreaType areaType, const ObjectTransform& objectTransform)
    {
        addGeometry(shape, transform, areaType, objectTransform);
    }

    void RecastMeshBuilder::addGeometry(const Physics::NavigationShape& shape, const glm::dmat4& transform,
        AreaType areaType, const ObjectTransform& objectTransform)
    {
        const auto emit = [&](const Physics::NavigationShape::Triangle& triangle) {
            mTriangles.push_back({ areaType, triangle });
        };
        const auto addMesh = [&](const Physics::TriangleMesh& mesh, const Physics::NavigationPart& part) {
            const auto pose = transform * part.mTransform;
            for (const auto& face : mesh.mTriangles)
            {
                Physics::NavigationShape::Triangle vertices;
                Misc::Boundsd bounds;
                for (std::size_t i = 0; i < 3; ++i)
                {
                    const auto& v = mesh.mVertices.at(face[i]);
                    const auto point = Misc::Convert::fromGlm(glm::dvec3(pose
                        * glm::dvec4(v.x() * part.mScale.x(), v.y() * part.mScale.y(), v.z() * part.mScale.z(), 1.0)));
                    bounds.expandBy(point);
                    // Recast and the source mesh use opposite winding.
                    vertices[2 - i] = point;
                }
                if (bounds.xMax() >= mBounds.mMin.x() && bounds.yMax() >= mBounds.mMin.y()
                    && bounds.xMin() <= mBounds.mMax.x() && bounds.yMin() <= mBounds.mMax.y())
                    emit(vertices);
            }
        };

        if (shape.mTerrain)
            addMesh(*shape.mTerrain, shape.mParts().at(0));
        else if (shape.mSource && shape.mSource->mRoot
            && std::holds_alternative<std::shared_ptr<const Physics::TriangleMesh>>(*shape.mSource->mRoot))
            addMesh(*std::get<std::shared_ptr<const Physics::TriangleMesh>>(*shape.mSource->mRoot), shape.mParts().at(0));
        else if (shape.mSource && !(shape.mAvoid ? shape.mSource->mAvoid : shape.mSource->mChildren).empty())
        {
            const auto& children = shape.mAvoid ? shape.mSource->mAvoid : shape.mSource->mChildren;
            const auto parts = shape.mParts();
            if (parts.size() != children.size() + 1)
                throw InvalidArgument("Collision source and placement have different child counts");
            for (std::size_t i = 0; i < children.size(); ++i)
            {
                const auto* mesh = std::get_if<std::shared_ptr<const Physics::TriangleMesh>>(&children[i].mShape);
                if (mesh && *mesh)
                    addMesh(**mesh, parts[i + 1]);
                else
                    addMesh(navigationPrimitive(children[i].mShape), parts[i + 1]);
            }
        }
        else
            shape.mTriangles(transform, mBounds.mMin, mBounds.mMax, emit);
        mSources.push_back({ shape.mSource, objectTransform, areaType });
    }

    void RecastMeshBuilder::addWater(const Misc::Vec2i& cellPosition, const Water& water)
    {
        mWater.push_back(CellWater{ cellPosition, water });
    }

    void RecastMeshBuilder::addHeightfield(const Misc::Vec2i& cellPosition, int cellSize, float height)
    {
        if (const auto intersection = getIntersection(mBounds, maxCellTileBounds(cellPosition, cellSize)))
            mFlatHeightfields.emplace_back(FlatHeightfield{ cellPosition, cellSize, height });
    }

    void RecastMeshBuilder::addHeightfield(const Misc::Vec2i& cellPosition, int cellSize, const float* heights,
        std::size_t size, float minHeight, float maxHeight)
    {
        const auto intersection = getIntersection(mBounds, maxCellTileBounds(cellPosition, cellSize));
        if (!intersection.has_value())
            return;
        const Misc::Vec3f shift = getHeightfieldShift(cellPosition, cellSize, minHeight, maxHeight);
        const float stepSize = getHeightfieldScale(cellSize, size);
        const int halfCellSize = cellSize / 2;
        const auto local = [&](float v, float offset) { return (v - offset + halfCellSize) / stepSize; };
        const auto index
            = [&](float v, int add) { return std::clamp<int>(static_cast<int>(v) + add, 0, static_cast<int>(size)); };
        const std::size_t minX = index(std::round(local(intersection->mMin.x(), shift.x())), -1);
        const std::size_t minY = index(std::round(local(intersection->mMin.y(), shift.y())), -1);
        const std::size_t maxX = index(std::round(local(intersection->mMax.x(), shift.x())), 1);
        const std::size_t maxY = index(std::round(local(intersection->mMax.y(), shift.y())), 1);
        const std::size_t endX = std::min(maxX + 1, size);
        const std::size_t endY = std::min(maxY + 1, size);
        const std::size_t sliceSize = (endX - minX) * (endY - minY);
        if (sliceSize == 0)
            return;
        std::vector<float> tileHeights;
        tileHeights.reserve(sliceSize);
        for (std::size_t y = minY; y < endY; ++y)
            for (std::size_t x = minX; x < endX; ++x)
                tileHeights.push_back(heights[x + y * size]);
        Heightfield heightfield;
        heightfield.mCellPosition = cellPosition;
        heightfield.mCellSize = cellSize;
        heightfield.mLength = static_cast<std::uint8_t>(endY - minY);
        heightfield.mMinHeight = minHeight;
        heightfield.mMaxHeight = maxHeight;
        heightfield.mHeights = std::move(tileHeights);
        heightfield.mOriginalSize = size;
        heightfield.mMinX = static_cast<std::uint8_t>(minX);
        heightfield.mMinY = static_cast<std::uint8_t>(minY);
        mHeightfields.push_back(std::move(heightfield));
    }

    std::shared_ptr<RecastMesh> RecastMeshBuilder::create(const Version& version) &&
    {
        mTriangles.erase(std::remove_if(mTriangles.begin(), mTriangles.end(), isNan), mTriangles.end());
        std::sort(mTriangles.begin(), mTriangles.end());
        std::sort(mWater.begin(), mWater.end());
        std::sort(mHeightfields.begin(), mHeightfields.end());
        std::sort(mFlatHeightfields.begin(), mFlatHeightfields.end());
        Mesh mesh = makeMesh(std::move(mTriangles));
        return std::make_shared<RecastMesh>(version, std::move(mesh), std::move(mWater), std::move(mHeightfields),
            std::move(mFlatHeightfields), std::move(mSources));
    }

}
