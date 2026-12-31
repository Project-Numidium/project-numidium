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

    Render::ShapeBasis readEgmBasis(std::istream& stream, size_t symmetric, size_t asymmetric)
    {
        std::array<unsigned char, 64> header;
        if (!stream.read(reinterpret_cast<char*>(header.data()), header.size())
            || std::string_view(reinterpret_cast<const char*>(header.data()), 8) != "FREGM002")
            throw std::runtime_error("Invalid EGM header");
        const auto count = word(&header[8]);
        if (!count || count > 65535 || word(&header[12]) != symmetric || word(&header[16]) != asymmetric
            || symmetric + asymmetric > 1024)
            throw std::runtime_error("Incompatible EGM basis dimensions");
        Render::ShapeBasis result;
        result.mCount = count;
        std::vector<unsigned char> data(4 + 6 * count);
        for (size_t mode = 0; mode < symmetric + asymmetric; ++mode)
        {
            if (!stream.read(reinterpret_cast<char*>(data.data()), data.size()))
                throw std::runtime_error("Incomplete EGM basis");
            const float scale = std::bit_cast<float>(word(data.data()));
            if (!std::isfinite(scale))
                throw std::runtime_error("Invalid EGM coefficient");
            result.mScale.push_back(scale);
            const auto* src = data.data() + 4;
            for (unsigned j = 0; j < count; ++j)
            {
                auto& delta = result.mOffsets.emplace_back();
                for (int k = 0; k < 3; ++k, src += 2)
                    delta[k] = static_cast<int16_t>(src[0] | (src[1] << 8));
            }
        }
        return result;
    }

    std::vector<glm::vec3> readEgm(
        std::istream& stream, std::span<const float> symmetric, std::span<const float> asymmetric)
    {
        const auto basis = readEgmBasis(stream, symmetric.size(), asymmetric.size());
        std::vector<float> weights(symmetric.begin(), symmetric.end());
        weights.insert(weights.end(), asymmetric.begin(), asymmetric.end());
        return basis.evaluate(weights);
    }
}
