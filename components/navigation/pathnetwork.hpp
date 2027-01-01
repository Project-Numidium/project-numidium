#pragma once

#include <components/misc/vector.hpp>

#include <cstdint>
#include <map>
#include <memory>
#include <set>
#include <utility>
#include <vector>

namespace ESM
{
    struct Pathgrid;
}

namespace Navigation
{
    // Immutable authored positions, directed edges and placement-controlled points.
    struct PathNetwork
    {
        std::vector<Misc::Vec3f> mPoints;
        std::vector<std::pair<std::size_t, std::size_t>> mEdges;
        std::map<std::uint32_t, std::vector<std::size_t>> mLinks;

        // Adapt to the existing PathgridGraph at the routing boundary.
        std::shared_ptr<const ESM::Pathgrid> routingGrid(const std::set<std::uint32_t>& disabled) const;
    };
}
