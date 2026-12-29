#include "viewportprojection.hpp"

#include <glm/ext/matrix_clip_space.hpp>
#include <glm/ext/matrix_transform.hpp>
#include <glm/matrix.hpp>

#include <algorithm>
#include <cmath>

namespace SceneUtil
{
    glm::dmat4 viewMatrix(const Render::CameraView& view)
    {
        const auto vector = [](const auto& v) { return glm::dvec3(v[0], v[1], v[2]); };
        const auto eye = vector(view.mEye);
        return glm::lookAtRH(eye, eye + vector(view.mForward), vector(view.mUp));
    }

    glm::dmat4 projectionMatrix(const Render::Perspective& perspective)
    {
        const auto& [fov, nearClip, farClip, width, height, offset] = perspective;
        auto result
            = glm::perspectiveRH_NO(glm::radians(double(fov)), perspective.aspect(), double(nearClip), double(farClip));
        if (width > 0 && height > 0)
            result = glm::translate(glm::dmat4(1), glm::dvec3(2.0 * offset[0] / width, 2.0 * offset[1] / height, 0))
                * result;
        return result;
    }

    std::optional<glm::dvec3> worldPointFromViewport(
        const glm::dmat4& view, const glm::dmat4& projection, double x, double y, std::optional<double> depth)
    {
        if (!(x >= 0 && x <= 1 && y >= 0 && y <= 1))
            return {};

        // Use the same near clip plane as the viewer when no depth is requested.
        double z = -1;
        if (depth)
        {
            const auto clip = projection * glm::dvec4(0, 0, -*depth, 1);
            if (!(*depth > 0 && clip.w > 0))
                return {};
            z = clip.z / clip.w;
        }
        const auto transform = projection * view;
        if (glm::determinant(transform) == 0)
            return {};
        const auto point = glm::inverse(transform) * glm::dvec4(2 * x - 1, 1 - 2 * y, z, 1);
        if (!(point.w > 0 && std::isfinite(point.w)))
            return {};
        const auto world = glm::dvec3(point) / point.w;
        if (!std::isfinite(world.x) || !std::isfinite(world.y) || !std::isfinite(world.z))
            return {};
        return world;
    }

    std::optional<glm::dvec2> viewportPointFromWorld(
        const glm::dmat4& view, const glm::dmat4& projection, const glm::dvec3& point)
    {
        const auto clip = projection * (view * glm::dvec4(point, 1));
        if (!(clip.w > 0 && std::isfinite(clip.w)))
            return {};
        // Allow for rounding when a point lies exactly on a frustum plane.
        const double limit = clip.w * (1 + 1e-9);
        if (!(std::abs(clip.x) <= limit && std::abs(clip.y) <= limit && std::abs(clip.z) <= limit))
            return {};
        return glm::dvec2(
            std::clamp((1 + clip.x / clip.w) * 0.5, 0.0, 1.0), std::clamp((1 - clip.y / clip.w) * 0.5, 0.0, 1.0));
    }
}
