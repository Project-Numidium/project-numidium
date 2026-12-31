#include "morph.hpp"

#include <algorithm>
#include <cmath>
#include <glm/geometric.hpp>
#include <stdexcept>

namespace Render
{
    std::vector<glm::vec3> ShapeBasis::evaluate(std::span<const float> weights) const
    {
        if (weights.size() != mScale.size() || mOffsets.size() != weights.size() * mCount)
            throw std::runtime_error("Invalid morph basis dimensions");
        std::vector<glm::vec3> result(mCount, glm::vec3(0));
        for (size_t i = 0; i < weights.size(); ++i)
        {
            const auto gain = weights[i] * mScale[i];
            if (!std::isfinite(gain))
                throw std::runtime_error("Invalid morph coefficient");
            if (gain != 0)
                for (size_t j = 0; j < mCount; ++j)
                    result[j] += mOffsets[i * mCount + j] * gain;
        }
        for (const auto& p : result)
            if (!std::isfinite(p.x) || !std::isfinite(p.y) || !std::isfinite(p.z))
                throw std::runtime_error("Invalid morph offset");
        return result;
    }

    TexturePtr blendDetail(TexturePtr low, TexturePtr high, float amount, bool normal)
    {
        if (!low || amount >= 1)
            return high ? high : low;
        if (!high || amount <= 0 || low == high)
            return low;
        if (low->mWidth != high->mWidth || low->mHeight != high->mHeight || low->mBottomLeft != high->mBottomLeft)
            return amount < .5f ? low : high;
        auto out = std::make_shared<Texture>();
        out->mWidth = low->mWidth;
        out->mHeight = low->mHeight;
        out->mBottomLeft = low->mBottomLeft;
        auto& pixels = out->mPixels;
        pixels = unpackRgba(*low);
        const auto other = unpackRgba(*high);
        for (size_t i = 0; i < pixels.size(); i += 4)
        {
            for (size_t j = i; j < i + 4; ++j)
                pixels[j] = static_cast<std::uint8_t>(std::lerp(float(pixels[j]), float(other[j]), amount) + .5f);
            if (normal)
            {
                glm::vec3 n(pixels[i], pixels[i + 1], pixels[i + 2]);
                n -= 127.5f;
                n = glm::dot(n, n) > 1.f ? glm::normalize(n) : glm::vec3(0, 0, 1);
                for (int j = 0; j < 3; ++j)
                    pixels[i + j] = static_cast<std::uint8_t>(n[j] * 127.5f + 128.f);
            }
        }
        return out;
    }

    bool ColorBasis::matches(const Texture& cache, std::span<const float> weights) const
    {
        if (!mWidth || !mHeight || cache.mWidth != mWidth || cache.mHeight != mHeight || weights.size() != mScale.size())
            return false;
        // A plugin can change the NPC, race or EGT without replacing the baked texture.
        // Compare a sparse grid in compressed color space, allowing for BC3 quantization.
        const auto pixels = unpackRgba(cache);
        const auto size = mWidth * mHeight;
        float error = 0;
        unsigned samples = 0;
        for (unsigned y = 0; y < mHeight; y += std::max(1u, mHeight / 16))
            for (unsigned x = 0; x < mWidth; x += std::max(1u, mWidth / 16))
                for (unsigned c = 0; c < 3; ++c)
                {
                    float expected = 127.f;
                    const auto k = (mHeight - 1 - y) * mWidth + x + c * size;
                    for (size_t i = 0; i < weights.size(); ++i)
                        expected += .5f * mScale[i] * weights[i] * mPlanes[i * size * 3 + k];
                    error += std::abs(pixels[4 * (y * mWidth + x) + c] - std::clamp(expected, 0.f, 255.f));
                    ++samples;
                }
        return error <= 3.f * samples;
    }

    TexturePtr ColorBasis::compose(
        const Texture& base, std::span<const float> weights, const Texture* detail, const Texture* cache) const
    {
        if (weights.size() != mScale.size())
            throw std::runtime_error("Incompatible FaceGen texture coefficients");
        const auto pixels = Render::unpackRgba(base);
        const auto overlay = detail ? Render::unpackRgba(*detail) : std::vector<std::uint8_t>{};
        const unsigned size = mWidth * mHeight;
        if (cache && (cache->mWidth != mWidth || cache->mHeight != mHeight))
            throw std::runtime_error("Incompatible FaceGen cache dimensions");
        const auto baked = cache ? unpackRgba(*cache) : std::vector<std::uint8_t>{};
        std::vector<float> delta(cache ? 0 : size * 3);
        for (std::size_t mode = 0; !cache && mode < weights.size(); ++mode)
        {
            const float gain = mScale[mode] * weights[mode];
            if (!std::isfinite(gain) || std::abs(gain) > 1e5f)
                throw std::runtime_error("Invalid FaceGen texture weight");
            if (gain == 0)
                continue;
            const auto* plane = mPlanes.data() + mode * delta.size();
            for (std::size_t j = 0; j < delta.size(); ++j)
                delta[j] += gain * plane[j];
        }
        auto out = std::make_shared<Render::Texture>();
        out->mWidth = std::max(mWidth, base.mWidth);
        out->mHeight = std::max(mHeight, base.mHeight);
        out->mBottomLeft = base.mBottomLeft;
        out->mPixels.resize(std::size_t(out->mWidth) * out->mHeight * 4);
        for (unsigned y = 0; y < out->mHeight; ++y)
            for (unsigned x = 0; x < out->mWidth; ++x)
            {
                const auto src = [&](const Render::Texture& t) {
                    return 4 * ((y * t.mHeight / out->mHeight) * t.mWidth + x * t.mWidth / out->mWidth);
                };
                const auto i = src(base);
                const auto j = 4 * (y * out->mWidth + x);
                // EGT rows start at the bottom, unlike the DDS diffuse and detail maps.
                const auto k = (mHeight - 1 - y * mHeight / out->mHeight) * mWidth + x * mWidth / out->mWidth;
                for (unsigned channel = 0; channel < 3; ++channel)
                {
                    // The baked DDS encodes the same signed RGB deltas at half scale.
                    const float change = cache ? 2.f * (int(baked[src(*cache) + channel]) - 127)
                                               : delta[k + channel * size];
                    const auto adjusted = pixels[i + channel] + change;
                    // Age detail modulates the complexion around RGB565 neutral gray.
                    constexpr float neutral[3] = { 66, 65, 66 };
                    const float factor = detail ? overlay[src(*detail) + channel] / neutral[channel] : 1.f;
                    out->mPixels[j + channel]
                        = static_cast<std::uint8_t>(std::clamp(adjusted * factor + .5f, 0.f, 255.f));
                }
                out->mPixels[j + 3] = pixels[i + 3];
            }
        return out;
    }
}
