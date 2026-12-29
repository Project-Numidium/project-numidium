#ifndef NUMIDIUM_COMPONENTS_DETOURNAVIGATOR_RECASTMESHBUILDER_H
#define NUMIDIUM_COMPONENTS_DETOURNAVIGATOR_RECASTMESHBUILDER_H

#include "recastmesh.hpp"
#include "tilebounds.hpp"
#include <components/misc/vector.hpp>
#include <glm/mat4x4.hpp>

#include <components/physics/navigation.hpp>

#include <array>
#include <memory>
#include <tuple>
#include <vector>

namespace DetourNavigator
{
    struct RecastMeshTriangle
    {
        AreaType mAreaType;
        std::array<Misc::Vec3f, 3> mVertices;

        friend inline bool operator<(const RecastMeshTriangle& lhs, const RecastMeshTriangle& rhs)
        {
            return std::tie(lhs.mAreaType, lhs.mVertices) < std::tie(rhs.mAreaType, rhs.mVertices);
        }
    };

    class RecastMeshBuilder
    {
    public:
        explicit RecastMeshBuilder(const TileBounds& bounds) noexcept;

        void addGeometry(const Physics::NavigationShape& shape, const glm::dmat4& transform,
            AreaType areaType, const ObjectTransform& objectTransform);

        void addObject(const Physics::NavigationShape& shape, const glm::dmat4& transform, AreaType areaType,
            const ObjectTransform& objectTransform);

        void addWater(const Misc::Vec2i& cellPosition, const Water& water);

        void addHeightfield(const Misc::Vec2i& cellPosition, int cellSize, float height);

        void addHeightfield(const Misc::Vec2i& cellPosition, int cellSize, const float* heights, std::size_t size,
            float minHeight, float maxHeight);

        std::shared_ptr<RecastMesh> create(const Version& version) &&;

    private:
        const TileBounds mBounds;
        std::vector<RecastMeshTriangle> mTriangles;
        std::vector<CellWater> mWater;
        std::vector<Heightfield> mHeightfields;
        std::vector<FlatHeightfield> mFlatHeightfields;
        std::vector<MeshSource> mSources;
    };

    Mesh makeMesh(std::vector<RecastMeshTriangle>&& triangles, const Misc::Vec3f& shift = Misc::Vec3f());

    Mesh makeMesh(const Heightfield& heightfield);
}

#endif
