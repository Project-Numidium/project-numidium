#ifndef NUMIDIUM_COMPONENTS_NAVIGATION_ROUTE_HPP
#define NUMIDIUM_COMPONENTS_NAVIGATION_ROUTE_HPP

#include <deque>
#include <functional>
#include <iterator>

#include <osg/Vec3f>

namespace Misc
{
    class CoordinateConverter;
}

namespace Navigation
{
    class PathgridGraph;

    using Route = std::deque<osg::Vec3f>;
    using ClearPath = std::function<bool(const osg::Vec3f&, const osg::Vec3f&)>;

    void buildPathgridRoute(const osg::Vec3f& startPoint, const osg::Vec3f& endPoint, const PathgridGraph& graph,
        const Misc::CoordinateConverter& converter, const ClearPath& clear, std::back_insert_iterator<Route> out);

    struct UpdateOptions
    {
        bool mCanMoveByZ;
        bool mShorten;
        bool mRemoveLoops;
    };

    void updateRoute(Route& path, const osg::Vec3f& position, float pointTolerance, float destinationTolerance,
        UpdateOptions options, const ClearPath& isValidShortcut);
}

#endif
