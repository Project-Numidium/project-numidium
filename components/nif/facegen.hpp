#ifndef NUMIDIUM_NIF_FACEGEN_HPP
#define NUMIDIUM_NIF_FACEGEN_HPP

#include <components/render/texture.hpp>
#include <glm/vec3.hpp>
#include <iosfwd>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace Nif
{
    struct FaceControls
    {
        using Weights = std::vector<float>;
        using Sliders = std::map<std::string, float>;
        struct Axis
        {
            Weights mValues;
            float mOffset = 0;
            float project(std::span<const float> weights) const;
            void set(Weights& weights, float target) const;
        };
        std::map<std::string, Axis> mShape, mTexture;
        Axis mShapeAge, mTextureAge, mShapeGender, mTextureGender;
        static FaceControls read(std::istream& input);
        float apply(Weights& shape, Weights& texture, const Sliders& sliders, std::optional<float> age,
            std::optional<float> gender) const;
    };

    struct TextureBasis
    {
        unsigned mWidth, mHeight;
        std::vector<float> mScale;
        std::vector<std::int8_t> mPlanes;
        static TextureBasis read(std::istream& input);
        Render::TexturePtr compose(
            const Render::Texture& base, std::span<const float> weights, const Render::Texture* detail) const;
    };

    bool applyTriMorph(std::istream& input, std::string_view name, float amount, std::span<glm::vec3> positions);
}
#endif
