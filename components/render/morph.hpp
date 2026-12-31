#ifndef NUMIDIUM_RENDER_MORPH_HPP
#define NUMIDIUM_RENDER_MORPH_HPP

#include "texture.hpp"
#include <glm/vec3.hpp>
#include <span>

namespace Render
{
    struct Mesh;

    // Mode-major offsets in source vertex order. Each instance supplies only weights.
    struct ShapeBasis
    {
        unsigned mCount = 0;
        std::vector<float> mScale;
        std::vector<glm::vec3> mOffsets;
        std::vector<glm::vec3> evaluate(std::span<const float> weights) const;
    };

    TexturePtr blendDetail(TexturePtr low, TexturePtr high, float amount, bool normal);

    struct ColorBasis
    {
        unsigned mWidth = 0, mHeight = 0;
        std::vector<float> mScale;
        std::vector<std::int8_t> mPlanes;
        bool matches(const Texture& cache, std::span<const float> weights) const;
        TexturePtr compose(const Texture& base, std::span<const float> weights, const Texture* detail,
            const Texture* cache = nullptr) const;
    };

    // Immutable once handed to a scene. Revisions share all unchanged streams and source data.
    struct MorphState
    {
        std::shared_ptr<const Mesh> mNeutral;
        std::shared_ptr<const ShapeBasis> mShape;
        std::shared_ptr<const std::vector<glm::vec3>> mDetailShape;
        bool mAdjustNormals = false;
        std::vector<float> mWeights;
        float mAmount = 0;
        std::shared_ptr<const ColorBasis> mColor;
        std::vector<float> mColorWeights;
        TexturePtr mBase, mOverlay, mNormal;
    };
}

#endif
