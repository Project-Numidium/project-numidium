#include "collisionshape.hpp"

#include <limits>
#include <stdexcept>

namespace Resource
{
    Physics::TriangleMesh Heightfield::triangulate() const
    {
        if (mColumns < 2 || mRows < 2 || !(mSpacing > 0)
            || static_cast<std::uint64_t>(mColumns) * mRows != mHeights.size()
            || mHeights.size() > std::numeric_limits<std::uint32_t>::max())
            throw std::invalid_argument("Invalid collision heightfield");

        Physics::TriangleMesh mesh;
        mesh.mVertices.reserve(mHeights.size());
        mesh.mTriangles.reserve(2ull * (mColumns - 1) * (mRows - 1));
        for (std::uint32_t y = 0; y < mRows; ++y)
            for (std::uint32_t x = 0; x < mColumns; ++x)
            {
                const auto a = x + y * mColumns;
                mesh.mVertices.emplace_back(x * mSpacing, y * mSpacing, mHeights[a]);
                if (x + 1 == mColumns || y + 1 == mRows)
                    continue;
                const auto b = a + 1;
                const auto c = b + mColumns;
                const auto d = a + mColumns;
                if (mAlternatingDiagonals && (x + y) % 2)
                {
                    mesh.mTriangles.push_back({ a, b, d });
                    mesh.mTriangles.push_back({ b, c, d });
                }
                else
                {
                    mesh.mTriangles.push_back({ a, b, c });
                    mesh.mTriangles.push_back({ a, c, d });
                }
            }
        return mesh;
    }
}
