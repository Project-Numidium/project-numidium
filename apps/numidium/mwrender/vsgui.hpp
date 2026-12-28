#ifndef NUMIDIUM_MWRENDER_VSGUI_HPP
#define NUMIDIUM_MWRENDER_VSGUI_HPP

#include <components/myguiplatform/uipresenter.hpp>

#include <vsg/app/CommandGraph.h>
#include <vsg/app/RenderGraph.h>

#include <filesystem>
#include <memory>

namespace MWRender
{
    struct SceneGraphs;
    osg::ref_ptr<MyGUIPlatform::UiPresenter> createVsgUi(const std::filesystem::path& screenshots);

    class VsgScene;
    class VsgPreviews;
    class UiPass
    {
    public:
        virtual ~UiPass() = default;
        virtual void prepare(osg::State& state, std::span<const MyGUIPlatform::Batch> batches, VkExtent2D extent,
            const VsgScene* scene, unsigned slot, bool uiOnly)
            = 0;
    };

    std::shared_ptr<UiPass> addUiPass(vsg::Window& window, vsg::CommandGraph& uploads, const SceneGraphs& graphs,
        VsgScene* scene, const VsgPreviews& previews, std::shared_ptr<UiPass> previous);
}

#endif
