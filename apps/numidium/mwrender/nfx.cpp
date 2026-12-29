#include "nfx.hpp"

#include <glslang/Public/ResourceLimits.h>
#include <glslang/Public/ShaderLang.h>
#include <glslang/SPIRV/GlslangToSpv.h>
#include <yaml-cpp/yaml.h>

#include <algorithm>
#include <cmath>
#include <set>
#include <stdexcept>

namespace MWRender
{
    namespace
    {
        struct Compiler
        {
            Compiler()
            {
                if (!glslang::InitializeProcess())
                    throw std::runtime_error("Cannot initialize GLSL compiler");
            }
            ~Compiler() { glslang::FinalizeProcess(); }
        };

        constexpr std::string_view sHeader = R"(#version 450
layout(location=0) in vec2 uv;
layout(location=0) out vec4 result;
layout(set=1,binding=0) uniform sampler2D sourceColor;
layout(set=1,binding=1) uniform sampler2D sceneDepth;
layout(set=1,binding=2,std140) uniform Controls { vec4 values[4]; vec4 frame; } nfx;
vec3 effect(vec3 color, float depth, vec2 pixelSize, float time)
{
)";

        void compile(const std::string& text, std::vector<std::uint32_t>& output)
        {
            static const Compiler compiler;
            glslang::TShader shader(EShLangFragment);
            const char* source = text.c_str();
            shader.setStrings(&source, 1);
            shader.setEnvInput(glslang::EShSourceGlsl, EShLangFragment, glslang::EShClientVulkan, 450);
            shader.setEnvClient(glslang::EShClientVulkan, glslang::EShTargetVulkan_1_0);
            shader.setEnvTarget(glslang::EShTargetSpv, glslang::EShTargetSpv_1_0);
            constexpr auto flags = static_cast<EShMessages>(EShMsgSpvRules | EShMsgVulkanRules);
            if (!shader.parse(GetDefaultResources(), 450, false, flags))
                throw std::runtime_error(shader.getInfoLog());
            glslang::TProgram program;
            program.addShader(&shader);
            if (!program.link(flags))
                throw std::runtime_error(program.getInfoLog());
            glslang::GlslangToSpv(*program.getIntermediate(EShLangFragment), output);
        }
    }

    std::shared_ptr<const EffectProgram> compileEffect(const std::string& source, const std::string& game)
    {
        const auto marker = source.find("\n---\n");
        if (marker == std::string::npos || marker > 8192 || source.size() > 65536)
            throw std::runtime_error("Expected an NFX header followed by --- and GLSL");
        const auto header = YAML::Load(source.substr(0, marker));
        if (header["version"].as<int>(0) != 1)
            throw std::runtime_error("Unsupported NFX version");
        if (header["game"] && header["game"].as<std::string>() != game)
            return {};
        auto effect = std::make_shared<EffectProgram>();
        effect->mName = header["name"].as<std::string>();
        effect->mAuthor = header["author"].as<std::string>("");
        effect->mDescription = header["description"].as<std::string>("");
        const auto stage = header["stage"].as<std::string>();
        if (stage != "hdr" && stage != "display")
            throw std::runtime_error("Stage must be hdr or display");
        effect->mHdr = stage == "hdr";
        effect->mDivisor = header["divisor"].as<unsigned>(1);
        if (effect->mDivisor != 1 && effect->mDivisor != 2 && effect->mDivisor != 4)
            throw std::runtime_error("Resolution divisor must be 1, 2 or 4");
        std::string text(sHeader);
        std::set<std::string> ids;
        auto params = header["parameters"];
        if (params && (!params.IsSequence() || params.size() > 16))
            throw std::runtime_error("Expected a list of up to 16 parameters");
        for (const auto& entry : params)
        {
            auto id = entry["id"].as<std::string>();
            constexpr std::string_view letters = "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ_";
            if (id.empty() || id.size() > 48 || letters.find(id.front()) == std::string_view::npos
                || id.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ_0123456789")
                    != std::string::npos
                || !ids.insert(id).second)
                throw std::runtime_error("Invalid or duplicate parameter name");
            const auto index = effect->mParameters.size();
            const auto& p = effect->mParameters.emplace_back(
                EffectParameter{ id, entry["label"].as<std::string>(id), entry["min"].as<float>(),
                    entry["max"].as<float>(), entry["default"].as<float>(), entry["step"].as<float>(.01f) });
            if (!std::isfinite(p.mMax - p.mMin) || !(p.mMin < p.mMax && p.mMin <= p.mDefault && p.mDefault <= p.mMax)
                || !(p.mStep > 0 && std::isfinite(p.mStep)))
                throw std::runtime_error("Invalid parameter range for " + id);
            text += "float " + id + "=nfx.values[" + std::to_string(index / 4) + "][" + std::to_string(index % 4)
                + "];\n";
        }
        // Effects supply a function body. Descriptor layout, entry point and output alpha belong to the renderer.
        const auto body = source.substr(marker + 5);
        if (body.find('#') != std::string::npos || body.find("layout") != std::string::npos
            || body.find('\0') != std::string::npos)
            throw std::runtime_error("An NFX body cannot declare a pipeline layout or preprocessor directives");
        text += "#line " + std::to_string(std::count(source.begin(), source.begin() + marker + 5, '\n') + 1) + "\n"
            + body;
        text += R"(
}
void main()
{
    vec3 c = effect(texture(sourceColor,uv).rgb,texture(sceneDepth,uv).r,
        1.0/vec2(textureSize(sourceColor,0)),nfx.frame.x);
    result = vec4(c,1.0);
}
)";
        compile(text, effect->mCode);
        return effect;
    }
}
