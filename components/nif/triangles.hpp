#ifndef NUMIDIUM_COMPONENTS_NIF_TRIANGLES_HPP
#define NUMIDIUM_COMPONENTS_NIF_TRIANGLES_HPP

#include <components/physics/trianglemesh.hpp>

namespace Nif
{
    inline void stripsToTriangleMesh(
        Physics::TriangleMesh& mesh, const std::vector<std::vector<unsigned short>>& strips)
    {
        for (const auto& strip : strips)
        {
            if (strip.size() < 3)
                continue;

            unsigned short a;
            unsigned short b = strip[0];
            unsigned short c = strip[1];
            for (std::size_t i = 2; i < strip.size(); i++)
            {
                a = b;
                b = c;
                c = strip[i];
                if (a == b || b == c || a == c)
                    continue;
                if (i % 2 == 0)
                    mesh.mTriangles.push_back({ a, b, c });
                else
                    mesh.mTriangles.push_back({ a, c, b });
            }
        }
    }
}

#endif
