#ifndef NUMIDIUM_COMPONENTS_FX_SAMPLER_HPP
#define NUMIDIUM_COMPONENTS_FX_SAMPLER_HPP

#include <components/render/texture.hpp>

#include <optional>

namespace Fx
{
    enum class SourceFormat
    {
        RED,
        RG,
        RGB,
        BGR,
        RGBA,
        BGRA
    };
    enum class SourceType
    {
        BYTE,
        UNSIGNED_BYTE,
        SHORT,
        UNSIGNED_SHORT,
        INT,
        UNSIGNED_INT,
        UNSIGNED_INT_24_8,
        HALF_FLOAT,
        FLOAT,
        DOUBLE
    };
    enum class InternalFormat
    {
        RED,
        R16F,
        R32F,
        RG,
        RG16F,
        RG32F,
        RGB,
        RGB16F,
        RGB32F,
        RGBA,
        RGBA16F,
        RGBA32F,
        DEPTH_COMPONENT16,
        DEPTH_COMPONENT24,
        DEPTH_COMPONENT32,
        DEPTH_COMPONENT32F
    };
    enum class Compression
    {
        USE_IMAGE_DATA_FORMAT,
        USE_USER_DEFINED_FORMAT,
        USE_ARB_COMPRESSION,
        USE_S3TC_DXT1_COMPRESSION,
        USE_S3TC_DXT3_COMPRESSION,
        USE_S3TC_DXT5_COMPRESSION,
        USE_PVRTC_2BPP_COMPRESSION,
        USE_PVRTC_4BPP_COMPRESSION,
        USE_ETC_COMPRESSION,
        USE_ETC2_COMPRESSION,
        USE_RGTC1_COMPRESSION,
        USE_RGTC2_COMPRESSION,
        USE_S3TC_DXT1c_COMPRESSION,
        USE_S3TC_DXT1a_COMPRESSION
    };
    enum class WrapMode
    {
        CLAMP_TO_EDGE,
        CLAMP_TO_BORDER,
        REPEAT,
        MIRROR
    };
    enum class FilterMode
    {
        LINEAR,
        LINEAR_MIPMAP_LINEAR,
        LINEAR_MIPMAP_NEAREST,
        NEAREST,
        NEAREST_MIPMAP_LINEAR,
        NEAREST_MIPMAP_NEAREST
    };
    enum class BlendFunc
    {
        DST_ALPHA,
        DST_COLOR,
        ONE,
        ONE_MINUS_DST_ALPHA,
        ONE_MINUS_DST_COLOR,
        ONE_MINUS_SRC_ALPHA,
        ONE_MINUS_SRC_COLOR,
        SRC_ALPHA,
        SRC_ALPHA_SATURATE,
        SRC_COLOR,
        CONSTANT_COLOR,
        ONE_MINUS_CONSTANT_COLOR,
        CONSTANT_ALPHA,
        ONE_MINUS_CONSTANT_ALPHA,
        ZERO
    };
    enum class BlendEquation
    {
        RGBA_MIN,
        RGBA_MAX,
        ALPHA_MIN,
        ALPHA_MAX,
        LOGIC_OP,
        FUNC_ADD,
        FUNC_SUBTRACT,
        FUNC_REVERSE_SUBTRACT
    };
    struct Sampler
    {
        std::string mName;
        Render::TexturePtr mImage;
        WrapMode mWrapS = WrapMode::CLAMP_TO_EDGE, mWrapT = WrapMode::CLAMP_TO_EDGE, mWrapR = WrapMode::CLAMP_TO_EDGE;
        FilterMode mMinFilter = FilterMode::LINEAR_MIPMAP_LINEAR, mMagFilter = FilterMode::LINEAR;
        Compression mCompression = Compression::USE_IMAGE_DATA_FORMAT;
        std::optional<SourceFormat> mSourceFormat;
        std::optional<SourceType> mSourceType;
        std::optional<InternalFormat> mInternalFormat;
    };
}
#endif
