#pragma once

#include <osg/Matrixd>
#include <osg/Vec2d>

#include <optional>

namespace SceneUtil
{
    // Normalized coordinates, top-left origin. Depth is forward camera distance, not ray length.
    std::optional<osg::Vec3d> worldPointFromViewport(const osg::Matrixd& view, const osg::Matrixd& projection,
        double x, double y, std::optional<double> depth = {});
    std::optional<osg::Vec2d> viewportPointFromWorld(
        const osg::Matrixd& view, const osg::Matrixd& projection, const osg::Vec3d& point);
}
