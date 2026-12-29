#ifndef NUMIDIUM_MWRENDER_VSGPREVIEWS_HPP
#define NUMIDIUM_MWRENDER_VSGPREVIEWS_HPP

#include <components/myguiplatform/uipresenter.hpp>
#include <map>
#include <vsg/app/CommandGraph.h>
#include <vsg/state/ImageView.h>

namespace osg
{
    class Texture2D;
}

namespace MWRender
{
    class VsgScene;
    class VsgPreviews
    {
        struct Target;
        std::map<osg::Texture2D*, std::shared_ptr<Target>> mTargets;

    public:
        bool needsMap() const;
        bool update(
            vsg::Window& window, const VsgScene* scene, std::span<const MyGUIPlatform::Batch> batches, unsigned frame);
        void attach(vsg::CommandGraph& graph) const;
        vsg::ref_ptr<vsg::ImageView> find(osg::Texture2D* texture) const;
    };
}

#endif
