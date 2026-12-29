#ifndef NUMIDIUM_COMPONENTS_FX_PASS_HPP
#define NUMIDIUM_COMPONENTS_FX_PASS_HPP

#include "sampler.hpp"
#include <array>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_set>


namespace Fx
{
    class Technique;

    class Pass
    {
    public:
        enum class Order
        {
            Forward,
            Post
        };

        enum class Type
        {
            None,
            Pixel,
            Compute
        };

        friend class Technique;

        Pass(Type type = Type::Pixel, Order order = Order::Post, bool ubo = false);

        void compile(Technique& technique, std::string_view preamble);

        std::string getTarget() const { return mTarget; }

        const std::array<std::string, 3>& getRenderTargets() const { return mRenderTargets; }

        std::string getName() const { return mName; }

        void dirty();

    private:
        std::string getPassHeader(Technique& technique, std::string_view preamble, bool fragOut = false);

        bool mCompiled;

        std::optional<std::string> mVertex;
        std::optional<std::string> mFragment;
        std::optional<std::string> mCompute;

        Type mType;
        Order mOrder;
        std::string mName;
        bool mLegacyGLSL;
        bool mUBO;

        std::array<std::string, 3> mRenderTargets;

        std::string mTarget;

        std::optional<BlendFunc> mBlendSource;
        std::optional<BlendFunc> mBlendDest;
        std::optional<BlendEquation> mBlendEq;
    };
}

#endif
