#include "facegen.hpp"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <istream>
#include <numeric>
#include <stdexcept>

namespace Nif
{
    namespace
    {
        void bytes(std::istream& input, void* target, std::size_t count)
        {
            if (!input.read(static_cast<char*>(target), count))
                throw std::runtime_error("Truncated FaceGen data");
        }

        unsigned word(std::istream& input)
        {
            std::uint8_t b[4];
            bytes(input, b, 4);
            return b[0] | (unsigned(b[1]) << 8) | (unsigned(b[2]) << 16) | (unsigned(b[3]) << 24);
        }

        float number(std::istream& input)
        {
            const auto f = std::bit_cast<float>(word(input));
            if (!std::isfinite(f))
                throw std::runtime_error("Non-finite FaceGen value");
            return f;
        }

        void header(std::istream& input, std::string_view type)
        {
            char magic[8];
            bytes(input, magic, 8);
            if (std::string_view(magic, 8) != type)
                throw std::runtime_error("Unknown FaceGen format");
        }

        std::string label(std::istream& input)
        {
            const auto length = word(input);
            if (length > 1024)
                throw std::runtime_error("Invalid FaceGen label");
            std::string name(length, 0);
            bytes(input, name.data(), length);
            if (!name.empty() && name.back() == 0)
                name.pop_back();
            return name;
        }
    }

    FaceControls FaceControls::read(std::istream& input)
    {
        header(input, "FRCTL001");
        word(input); // geometry and texture basis versions
        word(input);
        std::array<unsigned, 4> counts;
        for (auto& count : counts)
            if ((count = word(input)) > 256)
                throw std::runtime_error("Invalid control basis size");
        const auto axis = [&](unsigned count, bool offset) {
            Axis result;
            result.mValues.resize(count);
            for (auto& v : result.mValues)
                v = number(input);
            if (offset)
                result.mOffset = number(input);
            return result;
        };
        FaceControls result;
        for (unsigned group = 0; group < 4; ++group)
        {
            const auto count = word(input);
            if (count > 1024)
                throw std::runtime_error("Invalid control count");
            for (unsigned i = 0; i < count; ++i)
            {
                auto values = axis(counts[group], false);
                const auto name = label(input);
                if (group == 0 || group == 2)
                    (group == 0 ? result.mShape : result.mTexture).emplace(name, std::move(values));
            }
        }
        result.mShapeAge = axis(counts[0], true);
        result.mTextureAge = axis(counts[2], true);
        result.mShapeGender = axis(counts[0], true);
        result.mTextureGender = axis(counts[2], true);
        return result;
    }

    float FaceControls::Axis::project(std::span<const float> weights) const
    {
        if (weights.size() != mValues.size())
            throw std::runtime_error("FaceGen control dimension mismatch");
        return std::inner_product(weights.begin(), weights.end(), mValues.begin(), mOffset);
    }

    void FaceControls::Axis::set(Weights& weights, float target) const
    {
        const float norm = std::inner_product(mValues.begin(), mValues.end(), mValues.begin(), 0.f);
        if (norm > 1e-8f)
        {
            const auto scale = (target - project(weights)) / norm;
            for (std::size_t i = 0; i < weights.size(); ++i)
                weights[i] += scale * mValues[i];
        }
    }

    float FaceControls::apply(Weights& shape, Weights& texture, const Sliders& sliders, std::optional<float> age,
        std::optional<float> gender) const
    {
        mShapeAge.project(shape);
        mTextureAge.project(texture);
        for (const auto& [name, value] : sliders)
        {
            for (const auto* table : { &mShape, &mTexture })
            {
                auto& weights = table == &mShape ? shape : texture;
                if (const auto it = table->find(name); it != table->end())
                    for (std::size_t i = 0; i < weights.size(); ++i)
                        weights[i] += value * it->second.mValues[i];
            }
        }
        if (gender)
        {
            mShapeGender.set(shape, *gender);
            mTextureGender.set(texture, *gender);
        }
        if (age)
        {
            mShapeAge.set(shape, *age);
            mTextureAge.set(texture, *age);
        }
        return mTextureAge.project(texture);
    }

    TextureBasis TextureBasis::read(std::istream& input)
    {
        header(input, "FREGT003");
        TextureBasis result{};
        result.mHeight = word(input);
        result.mWidth = word(input);
        const auto count = word(input);
        const auto asymmetric = word(input);
        if (!count || count > 256 || asymmetric || !result.mHeight || !result.mWidth || result.mHeight > 2048
            || result.mWidth > 2048 || result.mWidth * result.mHeight > (64u << 20) / 3 / count)
            throw std::runtime_error("Invalid texture basis dimensions");
        input.ignore(40);
        const auto size = result.mWidth * result.mHeight * 3;
        result.mPlanes.resize(size * count);
        for (unsigned i = 0; i < count; ++i)
        {
            result.mScale.push_back(number(input));
            bytes(input, result.mPlanes.data() + i * size, size);
        }
        return result;
    }

    Render::TexturePtr TextureBasis::compose(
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

    bool applyTriMorph(std::istream& input, std::string_view name, float amount, std::span<glm::vec3> positions)
    {
        header(input, "FRTRI003");
        std::array<unsigned, 14> fields;
        for (auto& v : fields)
            v = word(input);
        if (fields[0] != positions.size() || fields[2] || fields[3] || fields[4] || fields[9] || fields[7] > 1024)
            return false;
        const auto offset
            = 12ull * fields[0] + 12ull * fields[1] + 8ull * fields[5] + (fields[6] ? 12ull * fields[1] : 0);
        input.seekg(64 + offset);
        for (unsigned index = 0; index < fields[7]; ++index)
        {
            const auto target = label(input);
            const float scale = number(input) * amount;
            if (!std::isfinite(scale) || std::abs(scale) > 1e5f)
                throw std::runtime_error("Invalid TRI morph scale");
            if (target != name)
            {
                input.seekg(6 * positions.size(), std::ios::cur);
                continue;
            }
            std::vector<unsigned char> data(6 * positions.size());
            bytes(input, data.data(), data.size());
            const auto* ptr = data.data();
            for (auto& vertex : positions)
                for (int axis = 0; axis < 3; ++axis, ptr += 2)
                    vertex[axis] += scale * static_cast<std::int16_t>(ptr[0] | (int(ptr[1]) << 8));
            return true;
        }
        return false;
    }
}
