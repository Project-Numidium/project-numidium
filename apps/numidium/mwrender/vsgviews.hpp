#ifndef NUMIDIUM_MWRENDER_VSGVIEWS_HPP
#define NUMIDIUM_MWRENDER_VSGVIEWS_HPP

#include <vsg/app/Camera.h>
#include <vsg/app/CommandGraph.h>
#include <vsg/app/View.h>
#include <vsg/state/ShaderStage.h>

namespace MWRender
{
    struct SceneGraphs
    {
        vsg::CommandGraph& mMain;
        vsg::CommandGraph& mReflection;
        vsg::CommandGraph& mShadow;
    };

    // Each world view selects both its pipeline stages and its range of indirect draws.
    enum class ScenePass : uint32_t
    {
        Main,
        Reflection,
        Shadow
    };

    constexpr vsg::Mask sceneMask(ScenePass pass)
    {
        return vsg::Mask{ 1 } << static_cast<uint32_t>(pass);
    }

    constexpr vsg::Mask colorViews = sceneMask(ScenePass::Main) | sceneMask(ScenePass::Reflection);

    constexpr uint32_t scenePassIndex(vsg::Mask mask)
    {
        if (mask == sceneMask(ScenePass::Shadow))
            return static_cast<uint32_t>(ScenePass::Shadow);
        if (mask == sceneMask(ScenePass::Reflection))
            return static_cast<uint32_t>(ScenePass::Reflection);
        return static_cast<uint32_t>(ScenePass::Main);
    }

    inline vsg::ref_ptr<vsg::View> sceneView(
        vsg::ref_ptr<vsg::Camera> camera, vsg::ref_ptr<vsg::Node> root, ScenePass pass = ScenePass::Main)
    {
        auto view = vsg::View::create(camera, root);
        view->mask = sceneMask(pass);
        return view;
    }

    void addShadowStage(vsg::ShaderStages& stages);
}

#endif
