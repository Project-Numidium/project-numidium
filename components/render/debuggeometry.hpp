#ifndef NUMIDIUM_COMPONENTS_RENDER_DEBUGGEOMETRY_HPP
#define NUMIDIUM_COMPONENTS_RENDER_DEBUGGEOMETRY_HPP

#include <glm/vec3.hpp>
#include <glm/vec4.hpp>

#include <memory>
#include <set>
#include <vector>

namespace Render
{
    struct DebugVertex
    {
        glm::vec3 mPosition;
        glm::vec4 mColor{ 1.f, .86f, .26f, 1.f };
    };

    struct DebugGeometry
    {
        std::vector<DebugVertex> mLines;
        std::vector<DebugVertex> mTriangles;

        void line(DebugVertex a, DebugVertex b)
        {
            mLines.push_back(a);
            mLines.push_back(b);
        }

        void marker(DebugVertex center, float radius)
        {
            for (int i = 0; i < 3; ++i)
            {
                auto a = center, b = center;
                a.mPosition[i] -= radius;
                b.mPosition[i] += radius;
                line(a, b);
            }
        }
    };

    // Producers publish completed tiles on the main thread. Physics updates its own batch in place.
    using DebugOverlay = std::set<std::shared_ptr<const DebugGeometry>>;
}

#endif
