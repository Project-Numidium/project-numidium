#include "egm.hpp"

#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <istream>
#include <stdexcept>
#include <string_view>

namespace Nif
{
    namespace
    {
        uint32_t word(const unsigned char* p)
        {
            return p[0] | (uint32_t(p[1]) << 8) | (uint32_t(p[2]) << 16) | (uint32_t(p[3]) << 24);
        }
    }

    bool matchesNeutralMesh(std::istream& stream, std::span<const glm::vec3> positions, size_t total)
    {
        std::array<unsigned char, 64> header;
        if (!stream.read(reinterpret_cast<char*>(header.data()), header.size())
            || std::string_view(reinterpret_cast<const char*>(header.data()), 8) != "FRTRI003"
            || word(&header[8]) != positions.size() || positions.size() + word(&header[44]) != total)
            return false;
        for (const auto& position : positions)
        {
            unsigned char xyz[12];
            if (!stream.read(reinterpret_cast<char*>(xyz), sizeof(xyz)))
                return false;
            for (int i = 0; i < 3; ++i)
                if (!(std::abs(position[i] - std::bit_cast<float>(word(&xyz[4 * i]))) < 0.0001f))
                    return false;
        }
        return true;
    }

    std::vector<glm::vec3> readEgm(
        std::istream& stream, std::span<const float> symmetric, std::span<const float> asymmetric)
    {
        std::array<unsigned char, 64> header;
        if (!stream.read(reinterpret_cast<char*>(header.data()), header.size())
            || std::string_view(reinterpret_cast<const char*>(header.data()), 8) != "FREGM002")
            throw std::runtime_error("Invalid EGM header");
        const auto count = word(&header[8]);
        if (!count || count > 65535 || word(&header[12]) != symmetric.size() || word(&header[16]) != asymmetric.size()
            || symmetric.size() + asymmetric.size() > 1024)
            throw std::runtime_error("Incompatible EGM basis dimensions");
        std::vector<glm::vec3> result(count, glm::vec3(0.f));
        std::vector<unsigned char> data(4 + 6 * count);
        for (auto weights : { symmetric, asymmetric })
            for (const float weight : weights)
            {
                if (!stream.read(reinterpret_cast<char*>(data.data()), data.size()))
                    throw std::runtime_error("Incomplete EGM basis");
                const float scale = std::bit_cast<float>(word(data.data())) * weight;
                if (!std::isfinite(scale))
                    throw std::runtime_error("Invalid EGM coefficient");
                const auto* src = data.data() + 4;
                for (auto& delta : result)
                    for (int k = 0; k < 3; ++k, src += 2)
                    {
                        const auto offset = static_cast<int16_t>(src[0] | (src[1] << 8));
                        delta[k] += scale * offset;
                        if (!std::isfinite(delta[k]))
                            throw std::runtime_error("Invalid EGM offset");
                    }
            }
        return result;
    }
}
