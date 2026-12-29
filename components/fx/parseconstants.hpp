#ifndef NUMIDIUM_COMPONENTS_FX_PARSECONSTANTS_HPP
#define NUMIDIUM_COMPONENTS_FX_PARSECONSTANTS_HPP

#include <array>
#include <string_view>



#include "technique.hpp"

namespace Fx
{
    namespace Constants
    {
        constexpr std::array<std::pair<std::string_view, Fx::FlagsType>, 6> TechniqueFlag = { {
            { "disable_interiors", Technique::Flag_Disable_Interiors },
            { "disable_exteriors", Technique::Flag_Disable_Exteriors },
            { "disable_underwater", Technique::Flag_Disable_Underwater },
            { "disable_abovewater", Technique::Flag_Disable_Abovewater },
            { "disable_sunglare", Technique::Flag_Disable_SunGlare },
            { "hidden", Technique::Flag_Hidden },
        } };

        constexpr std::array<std::pair<std::string_view, Fx::SourceFormat>, 6> SourceFormat = { {
            { "red", Fx::SourceFormat::RED },
            { "rg", Fx::SourceFormat::RG },
            { "rgb", Fx::SourceFormat::RGB },
            { "bgr", Fx::SourceFormat::BGR },
            { "rgba", Fx::SourceFormat::RGBA },
            { "bgra", Fx::SourceFormat::BGRA },
        } };

        constexpr std::array<std::pair<std::string_view, Fx::SourceType>, 10> SourceType = { {
            { "byte", Fx::SourceType::BYTE },
            { "unsigned_byte", Fx::SourceType::UNSIGNED_BYTE },
            { "short", Fx::SourceType::SHORT },
            { "unsigned_short", Fx::SourceType::UNSIGNED_SHORT },
            { "int", Fx::SourceType::INT },
            { "unsigned_int", Fx::SourceType::UNSIGNED_INT },
            { "unsigned_int_24_8", Fx::SourceType::UNSIGNED_INT_24_8 },
            { "half_float", Fx::SourceType::HALF_FLOAT },
            { "float", Fx::SourceType::FLOAT },
            { "double", Fx::SourceType::DOUBLE },
        } };

        constexpr std::array<std::pair<std::string_view, Fx::InternalFormat>, 16> InternalFormat = { {
            { "red", Fx::InternalFormat::RED },
            { "r16f", Fx::InternalFormat::R16F },
            { "r32f", Fx::InternalFormat::R32F },
            { "rg", Fx::InternalFormat::RG },
            { "rg16f", Fx::InternalFormat::RG16F },
            { "rg32f", Fx::InternalFormat::RG32F },
            { "rgb", Fx::InternalFormat::RGB },
            { "rgb16f", Fx::InternalFormat::RGB16F },
            { "rgb32f", Fx::InternalFormat::RGB32F },
            { "rgba", Fx::InternalFormat::RGBA },
            { "rgba16f", Fx::InternalFormat::RGBA16F },
            { "rgba32f", Fx::InternalFormat::RGBA32F },
            { "depth_component16", Fx::InternalFormat::DEPTH_COMPONENT16 },
            { "depth_component24", Fx::InternalFormat::DEPTH_COMPONENT24 },
            { "depth_component32", Fx::InternalFormat::DEPTH_COMPONENT32 },
            { "depth_component32f", Fx::InternalFormat::DEPTH_COMPONENT32F },
        } };

        constexpr std::array<std::pair<std::string_view, Fx::Compression>, 13> Compression = { {
            { "auto", Fx::Compression::USE_USER_DEFINED_FORMAT },
            { "arb", Fx::Compression::USE_ARB_COMPRESSION },
            { "s3tc_dxt1", Fx::Compression::USE_S3TC_DXT1_COMPRESSION },
            { "s3tc_dxt3", Fx::Compression::USE_S3TC_DXT3_COMPRESSION },
            { "s3tc_dxt5", Fx::Compression::USE_S3TC_DXT5_COMPRESSION },
            { "pvrtc_2bpp", Fx::Compression::USE_PVRTC_2BPP_COMPRESSION },
            { "pvrtc_4bpp", Fx::Compression::USE_PVRTC_4BPP_COMPRESSION },
            { "etc", Fx::Compression::USE_ETC_COMPRESSION },
            { "etc2", Fx::Compression::USE_ETC2_COMPRESSION },
            { "rgtc1", Fx::Compression::USE_RGTC1_COMPRESSION },
            { "rgtc2", Fx::Compression::USE_RGTC2_COMPRESSION },
            { "s3tc_dxt1c", Fx::Compression::USE_S3TC_DXT1c_COMPRESSION },
            { "s3tc_dxt1a", Fx::Compression::USE_S3TC_DXT1a_COMPRESSION },
        } };

        constexpr std::array<std::pair<std::string_view, Fx::WrapMode>, 4> WrapMode = { {
            { "clamp_to_edge", Fx::WrapMode::CLAMP_TO_EDGE },
            { "clamp_to_border", Fx::WrapMode::CLAMP_TO_BORDER },
            { "repeat", Fx::WrapMode::REPEAT },
            { "mirror", Fx::WrapMode::MIRROR },
        } };

        constexpr std::array<std::pair<std::string_view, Fx::FilterMode>, 6> FilterMode = { {
            { "linear", Fx::FilterMode::LINEAR },
            { "linear_mipmap_linear", Fx::FilterMode::LINEAR_MIPMAP_LINEAR },
            { "linear_mipmap_nearest", Fx::FilterMode::LINEAR_MIPMAP_NEAREST },
            { "nearest", Fx::FilterMode::NEAREST },
            { "nearest_mipmap_linear", Fx::FilterMode::NEAREST_MIPMAP_LINEAR },
            { "nearest_mipmap_nearest", Fx::FilterMode::NEAREST_MIPMAP_NEAREST },
        } };

        constexpr std::array<std::pair<std::string_view, Fx::BlendFunc>, 15> BlendFunc = { {
            { "dst_alpha", Fx::BlendFunc::DST_ALPHA },
            { "dst_color", Fx::BlendFunc::DST_COLOR },
            { "one", Fx::BlendFunc::ONE },
            { "one_minus_dst_alpha", Fx::BlendFunc::ONE_MINUS_DST_ALPHA },
            { "one_minus_dst_color", Fx::BlendFunc::ONE_MINUS_DST_COLOR },
            { "one_minus_src_alpha", Fx::BlendFunc::ONE_MINUS_SRC_ALPHA },
            { "one_minus_src_color", Fx::BlendFunc::ONE_MINUS_SRC_COLOR },
            { "src_alpha", Fx::BlendFunc::SRC_ALPHA },
            { "src_alpha_saturate", Fx::BlendFunc::SRC_ALPHA_SATURATE },
            { "src_color", Fx::BlendFunc::SRC_COLOR },
            { "constant_color", Fx::BlendFunc::CONSTANT_COLOR },
            { "one_minus_constant_color", Fx::BlendFunc::ONE_MINUS_CONSTANT_COLOR },
            { "constant_alpha", Fx::BlendFunc::CONSTANT_ALPHA },
            { "one_minus_constant_alpha", Fx::BlendFunc::ONE_MINUS_CONSTANT_ALPHA },
            { "zero", Fx::BlendFunc::ZERO },
        } };

        constexpr std::array<std::pair<std::string_view, Fx::BlendEquation>, 8> BlendEquation = { {
            { "rgba_min", Fx::BlendEquation::RGBA_MIN },
            { "rgba_max", Fx::BlendEquation::RGBA_MAX },
            { "alpha_min", Fx::BlendEquation::ALPHA_MIN },
            { "alpha_max", Fx::BlendEquation::ALPHA_MAX },
            { "logic_op", Fx::BlendEquation::LOGIC_OP },
            { "add", Fx::BlendEquation::FUNC_ADD },
            { "subtract", Fx::BlendEquation::FUNC_SUBTRACT },
            { "reverse_subtract", Fx::BlendEquation::FUNC_REVERSE_SUBTRACT },
        } };
    }
}

#endif
