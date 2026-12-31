#ifndef NUMIDIUM_NIF_FACEGEN_HPP
#define NUMIDIUM_NIF_FACEGEN_HPP

#include <components/render/morph.hpp>
#include <glm/vec3.hpp>
#include <array>
#include <iosfwd>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace Nif
{
    using Expressions = std::map<std::string, std::vector<glm::vec3>, std::less<>>;
    Expressions readExpressions(std::istream& input, size_t count);

    struct LipTrack
    {
        using Frame = std::array<float, 33>;
        int mFirst = 0;
        std::vector<Frame> mFrames;
        Frame sample(float seconds) const;
    };

    LipTrack readLipTrack(std::istream& input);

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

    struct TextureBasis : Render::ColorBasis
    {
        static TextureBasis read(std::istream& input);
    };

    bool applyTriMorph(std::istream& input, std::string_view name, float amount, std::span<glm::vec3> positions);
}
#endif
