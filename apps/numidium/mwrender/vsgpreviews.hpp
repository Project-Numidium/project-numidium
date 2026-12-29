#ifndef NUMIDIUM_MWRENDER_VSGPREVIEWS_HPP
#define NUMIDIUM_MWRENDER_VSGPREVIEWS_HPP

#include <components/myguiplatform/uipresenter.hpp>
#include <components/render/uitexture.hpp>
#include <map>
#include <vector>
#include <vsg/app/CommandGraph.h>
#include <vsg/state/ImageView.h>

namespace MWRender
{
    class VsgScene;
    class VsgPreviews
    {
        struct Target;
        std::map<const Render::UiTexture*, std::shared_ptr<Target>> mTargets;
        std::vector<std::shared_ptr<Target>> mMapSlots;

    public:
        bool needsMap() const;
        bool update(
            vsg::Window& window, const VsgScene* scene, std::span<const MyGUIPlatform::Batch> batches, unsigned frame);
        void attach(vsg::CommandGraph& graph) const;
        vsg::ref_ptr<vsg::ImageView> find(const Render::UiTexture* texture) const;
    };
}

#endif
