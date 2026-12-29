#ifndef NUMIDIUM_MYGUIPLATFORM_UIBATCH_HPP
#define NUMIDIUM_MYGUIPLATFORM_UIBATCH_HPP

#include "myguitexture.hpp"
#include <components/render/uitexture.hpp>

#include <memory>
#include <vector>

namespace MyGUI
{
    struct Vertex;
}

namespace MyGUIPlatform
{
    // Keep the layout data immutable until the presenter has staged the vertices.
    struct Batch
    {
        Render::UiTexturePtr mTexture;
        std::shared_ptr<const RgbaStream> mStream;
        std::shared_ptr<const std::vector<MyGUI::Vertex>> mVertices;
        Sampling mSampling;
        Blend mBlend = Blend::Alpha;
        size_t mVertexCount = 0;
    };
}

#endif
