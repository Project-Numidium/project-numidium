#ifndef NUMIDIUM_COMPONENTS_NAVIGATION_ROUTE_HPP
#define NUMIDIUM_COMPONENTS_NAVIGATION_ROUTE_HPP

#include <components/misc/vector.hpp>
#include <deque>
#include <functional>
#include <iterator>


namespace Misc
{
    class CoordinateConverter;
}

namespace Navigation
{
    class PathgridGraph;

    using Route = std::deque<Misc::Vec3f>;
    using ClearPath = std::function<bool(const Misc::Vec3f&, const Misc::Vec3f&)>;

    void buildPathgridRoute(const Misc::Vec3f& startPoint, const Misc::Vec3f& endPoint, const PathgridGraph& graph,
        const Misc::CoordinateConverter& converter, const ClearPath& clear, std::back_insert_iterator<Route> out);

    struct UpdateOptions
    {
        bool mCanMoveByZ;
        bool mShorten;
        bool mRemoveLoops;
    };

    void updateRoute(Route& path, const Misc::Vec3f& position, float pointTolerance, float destinationTolerance,
        UpdateOptions options, const ClearPath& isValidShortcut);
}

#endif
