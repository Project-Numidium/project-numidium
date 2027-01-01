#pragma once

#include <components/misc/vector.hpp>

#include <cstdint>
#include <map>
#include <memory>
#include <set>
#include <utility>
#include <vector>

namespace Navigation
{
    // Immutable authored positions, directed edges and placement-controlled points.
    struct PathNetwork
    {
        std::vector<Misc::Vec3f> mPoints;
        std::vector<std::pair<std::size_t, std::size_t>> mEdges;
        std::map<std::uint32_t, std::vector<std::size_t>> mLinks;

        std::size_t closestPoint(const Misc::Vec3f& position) const;
        std::shared_ptr<const PathNetwork> routingGrid(const std::set<std::uint32_t>& disabled) const;
    };
}
