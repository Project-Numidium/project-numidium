#ifndef NUMIDIUM_COMPONENTS_NIF_EGM_HPP
#define NUMIDIUM_COMPONENTS_NIF_EGM_HPP

#include <glm/vec3.hpp>
#include <iosfwd>
#include <span>
#include <vector>

namespace Nif
{
    // A TRI can append expression vertices to its neutral mesh.
    bool matchesNeutralMesh(std::istream& stream, std::span<const glm::vec3> positions, size_t total);

    // Evaluate the symmetric and asymmetric bases of a FaceGen geometry sidecar.
    // Offsets use the source NIF's vertex order, before skinning.
    std::vector<glm::vec3> readEgm(
        std::istream& stream, std::span<const float> symmetric, std::span<const float> asymmetric);
}

#endif
