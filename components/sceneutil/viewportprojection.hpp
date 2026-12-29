#pragma once

#include <components/render/scene.hpp>

#include <glm/mat4x4.hpp>
#include <glm/vec2.hpp>
#include <glm/vec3.hpp>

#include <optional>

namespace SceneUtil
{
    glm::dmat4 viewMatrix(const Render::CameraView& view);
    // CPU queries use [-1, 1] depth. The VSG renderer handles Vulkan depth and Y inversion.
    glm::dmat4 projectionMatrix(const Render::Perspective& perspective);

    // Normalized coordinates, top-left origin. Depth is forward camera distance, not ray length.
    std::optional<glm::dvec3> worldPointFromViewport(
        const glm::dmat4& view, const glm::dmat4& projection, double x, double y, std::optional<double> depth = {});
    std::optional<glm::dvec2> viewportPointFromWorld(
        const glm::dmat4& view, const glm::dmat4& projection, const glm::dvec3& point);
}
