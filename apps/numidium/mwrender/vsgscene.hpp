#ifndef NUMIDIUM_MWRENDER_VSGSCENE_HPP
#define NUMIDIUM_MWRENDER_VSGSCENE_HPP

#include <memory>
#include <vsg/app/Camera.h>
#include <vsg/nodes/Group.h>

namespace MWRender
{
    struct VsgOptions;

    class VsgScene
    {
        struct Impl;
        std::unique_ptr<Impl> mImpl;

    public:
        VsgScene(const VsgOptions& options, VkExtent2D extent, VkFormat format);
        ~VsgScene();
        vsg::ref_ptr<vsg::Group> root() const;
        vsg::ref_ptr<vsg::Camera> camera() const;
        void update(double seconds);
    };
}

#endif
