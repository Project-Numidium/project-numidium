#ifndef NUMIDIUM_MWRENDER_VSGVIEWS_HPP
#define NUMIDIUM_MWRENDER_VSGVIEWS_HPP

#include <bit>
#include <vsg/app/Camera.h>
#include <vsg/app/CommandGraph.h>
#include <vsg/app/View.h>
#include <vsg/state/ColorBlendState.h>
#include <vsg/state/DescriptorSetLayout.h>
#include <vsg/state/ShaderStage.h>

namespace MWRender
{
    class VsgFrames;
    struct SceneGraphs
    {
        vsg::CommandGraph& mMain;
        vsg::CommandGraph& mReflection;
        const vsg::CommandGraphs& mShadows;
        VsgFrames& mFrames;
    };

    // Each world view selects both its pipeline stages and its range of indirect draws.
    enum class ScenePass : uint32_t
    {
        Main,
        Reflection,
        Map,
        Shadow
    };

    constexpr vsg::Mask sceneMask(ScenePass pass)
    {
        return vsg::Mask{ 1 } << static_cast<uint32_t>(pass);
    }

    constexpr vsg::Mask colorViews = sceneMask(ScenePass::Main) | sceneMask(ScenePass::Reflection);

    constexpr unsigned maxCascades = 8;
    constexpr unsigned scenePassCount = static_cast<unsigned>(ScenePass::Shadow) + maxCascades;
    // A replay of the main view's sorted bin uses the same pipelines and camera.
    constexpr vsg::Mask foregroundMask = 1u << scenePassCount;
    constexpr int transparentBin = 10;
    constexpr vsg::Mask shadowViews = ((1u << maxCascades) - 1) * sceneMask(ScenePass::Shadow);

    constexpr uint32_t scenePassIndex(vsg::Mask mask)
    {
        return std::has_single_bit(mask) && mask < (1u << scenePassCount) ? std::countr_zero(mask) : 0;
    }

    inline vsg::ref_ptr<vsg::View> sceneView(
        vsg::ref_ptr<vsg::Camera> camera, vsg::ref_ptr<vsg::Node> root, ScenePass pass = ScenePass::Main)
    {
        auto view = vsg::View::create(camera, root);
        view->mask = sceneMask(pass);
        return view;
    }

    inline void configureSceneBlend(vsg::ColorBlendState& blend, VkBlendFactor src, VkBlendFactor dst)
    {
        blend.configureAttachments(true);
        auto& attachment = blend.attachments.front();
        attachment.srcColorBlendFactor = src;
        attachment.dstColorBlendFactor = dst;

        // Scene alpha stores 1 - reflectivity. A translucent layer attenuates the
        // reflection behind it by its coverage. Additive light has no coverage.
        const bool additive = dst == VK_BLEND_FACTOR_ONE;
        attachment.srcAlphaBlendFactor = additive ? VK_BLEND_FACTOR_ZERO : VK_BLEND_FACTOR_ONE;
        attachment.dstAlphaBlendFactor = additive ? VK_BLEND_FACTOR_ONE : VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
    }

    // Set zero is common to all lit pipelines. Set one belongs to each material.
    vsg::ref_ptr<vsg::DescriptorSetLayout> environmentLayout();
    vsg::ref_ptr<vsg::Group> unshadowedView(vsg::ref_ptr<vsg::Node> scene);

    void addMapStage(vsg::ShaderStages& stages, bool terrain);
    void addShadowStage(vsg::ShaderStages& stages);
}

#endif
