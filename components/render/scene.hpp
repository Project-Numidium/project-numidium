#ifndef NUMIDIUM_COMPONENTS_RENDER_SCENE_HPP
#define NUMIDIUM_COMPONENTS_RENDER_SCENE_HPP

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string_view>
#include <variant>
#include <vector>

namespace Render
{
    using Color = std::array<float, 4>;

    enum class Topology
    {
        Triangles,
        TriangleStrip,
        Lines,
    };

    struct PrimitiveView
    {
        Topology mTopology;
        std::span<const std::uint16_t> mIndices;
    };

    // Packed float attributes in source order. Borrowed storage must be consumed or copied
    // before releasing the source asset, including when scheduling deferred GPU uploads.
    template <std::size_t N>
    struct FloatStream
    {
        std::span<const std::byte> mBytes;

        std::size_t size() const { return mBytes.size() / (N * sizeof(float)); }
    };

    struct MeshView
    {
        FloatStream<3> mPositions;
        FloatStream<3> mNormals;
        FloatStream<3> mTangents;
        FloatStream<3> mBitangents;
        FloatStream<4> mColors;
        std::vector<FloatStream<2>> mTexCoords;
        std::vector<PrimitiveView> mPrimitives;
    };

    struct Material
    {
        Color mDiffuse;
        Color mAmbient;
        Color mEmissive;
        Color mSpecular;
        float mEmissiveMultiplier;
        float mShininess;
    };

    enum class TextureRole
    {
        Diffuse,
        Dark,
        Detail,
        Gloss,
        Emissive,
        Bump,
        Decal,
    };

    enum class PixelFormat
    {
        RGB,
        RGBA,
        BGR,
        BGRA,
        Palette,
        PaletteAlpha,
        DXT1,
        DXT3,
        DXT5,
        Unknown,
    };

    struct ImageView
    {
        struct Level
        {
            std::uint32_t mWidth;
            std::uint32_t mHeight;
            std::uint32_t mOffset;
        };

        PixelFormat mFormat = PixelFormat::Unknown;
        std::uint32_t mFaces = 1;
        std::vector<Level> mLevels;
        std::span<const std::uint8_t> mPixels;
        std::span<const std::uint32_t> mPalette;
    };

    // A controller supplies an unbound source later. External paths and embedded pixels borrow the asset.
    using TextureSource = std::variant<std::monostate, std::string_view, ImageView>;

    struct TextureView
    {
        TextureRole mRole;
        TextureSource mSource;
        std::uint32_t mUVSet;
        bool mWrapS;
        bool mWrapT;
    };

    struct Light
    {
        Color mColor;
        float mRadius;
        bool mFlicker;
        bool mFlickerSlow;
        bool mNegative;
        bool mPulse;
        bool mPulseSlow;
        bool mOffDefault;
    };

    // World-space vectors, Z up. Keep world precision until the backend constructs its view matrix.
    struct CameraView
    {
        std::array<double, 3> mEye;
        std::array<double, 3> mForward;
        std::array<double, 3> mUp;
    };

    // Projection inputs are independent of clip-space conventions and depth direction.
    struct Perspective
    {
        float mVerticalFovDegrees;
        float mNear;
        float mFar;
        int mWidth;
        int mHeight;
        std::array<float, 2> mPixelOffset;

        double aspect() const { return mHeight == 0 ? 1.0 : static_cast<double>(mWidth) / mHeight; }
    };
}

#endif
