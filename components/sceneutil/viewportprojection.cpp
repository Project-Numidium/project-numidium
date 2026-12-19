#include "viewportprojection.hpp"

#include <algorithm>
#include <cmath>

namespace SceneUtil
{
    std::optional<osg::Vec3d> worldPointFromViewport(const osg::Matrixd& view, const osg::Matrixd& projection,
        double x, double y, std::optional<double> depth)
    {
        if (!(x >= 0 && x <= 1 && y >= 0 && y <= 1))
            return {};

        // Use the same near clip plane as the viewer when no depth is requested.
        double z = -1;
        if (depth)
        {
            const auto clip = osg::Vec4d(0, 0, -*depth, 1) * projection;
            if (!(*depth > 0 && clip.w() > 0))
                return {};
            z = clip.z() / clip.w();
        }
        osg::Matrixd inverse;
        if (!inverse.invert(view * projection))
            return {};
        const auto point = osg::Vec4d(2 * x - 1, 1 - 2 * y, z, 1) * inverse;
        if (!(point.w() > 0))
            return {};
        return osg::Vec3d(point.x(), point.y(), point.z()) / point.w();
    }

    std::optional<osg::Vec2d> viewportPointFromWorld(
        const osg::Matrixd& view, const osg::Matrixd& projection, const osg::Vec3d& point)
    {
        const auto clip = osg::Vec4d(point, 1) * view * projection;
        if (!(clip.w() > 0 && std::isfinite(clip.w())))
            return {};
        // Allow for rounding when a point lies exactly on a frustum plane.
        const double limit = clip.w() * (1 + 1e-9);
        if (!(std::abs(clip.x()) <= limit && std::abs(clip.y()) <= limit && std::abs(clip.z()) <= limit))
            return {};
        return osg::Vec2d(std::clamp((1 + clip.x() / clip.w()) * 0.5, 0.0, 1.0),
            std::clamp((1 - clip.y() / clip.w()) * 0.5, 0.0, 1.0));
    }
}
