#include "morph.hpp"

#include <algorithm>
#include <cmath>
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

    Render::TexturePtr ColorBasis::compose(
        const Render::Texture& base, std::span<const float> weights, const Render::Texture* detail) const
    {
        if (weights.size() != mScale.size())
            throw std::runtime_error("Incompatible FaceGen texture coefficients");
        const auto pixels = Render::unpackRgba(base);
        const auto overlay = detail ? Render::unpackRgba(*detail) : std::vector<std::uint8_t>{};
        const unsigned size = mWidth * mHeight;
        std::vector<float> delta(size * 3);
        for (std::size_t mode = 0; mode < weights.size(); ++mode)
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
                    // EGT stores three signed planes, blue first. Preserve authored opacity.
                    const auto adjusted = pixels[i + channel] + delta[k + (2 - channel) * size];
                    // Stock age detail is additive around a quarter-intensity neutral gray (RGB565).
                    constexpr int neutral[3] = { 66, 65, 66 };
                    const auto offset = detail ? int(overlay[src(*detail) + channel]) - neutral[channel] : 0;
                    out->mPixels[j + channel]
                        = static_cast<std::uint8_t>(std::clamp(adjusted + offset + .5f, 0.f, 255.f));
                }
                out->mPixels[j + 3] = pixels[i + 3];
            }
        return out;
    }
}
