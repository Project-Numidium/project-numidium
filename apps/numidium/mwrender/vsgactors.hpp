#ifndef NUMIDIUM_MWRENDER_VSGACTORS_HPP
#define NUMIDIUM_MWRENDER_VSGACTORS_HPP

#include <cstdint>
#include <memory>
#include <vsg/app/Camera.h>
#include <vsg/core/Array.h>
#include <vsg/nodes/Group.h>

namespace Render
{
    struct Hierarchy;
}

namespace Resource
{
    class ImageManager;
}

namespace MWRender
{
    class VsgBounce;
    struct AuxiliaryViews;
    class VsgActors
    {
        struct Impl;
        std::unique_ptr<Impl> mImpl;

    public:
        explicit VsgActors(vsg::ref_ptr<vsg::vec4Array> lights, Resource::ImageManager* assets = nullptr);
        ~VsgActors();
        void enableMorphCompute();
        void sharePageResources(const VsgActors& source);
        void enablePaging(vsg::ref_ptr<vsg::Camera> camera, PFN_vkCmdDrawIndexedIndirectCountKHR drawCount);
        void gather(VsgBounce& field) const;
        void prepare(const AuxiliaryViews& views, unsigned slot);
        vsg::ref_ptr<vsg::Group> compute() const;
        enum class Mode
        {
            World,
            Pages,
            Preview
        };
        vsg::ref_ptr<vsg::Group> root() const;
        vsg::ref_ptr<vsg::Group> characters() const;
        vsg::ref_ptr<vsg::Group> player() const;
        vsg::ref_ptr<vsg::Group> firstPerson() const;
        vsg::ref_ptr<vsg::Group> staticCasters() const;
        vsg::ref_ptr<vsg::Group> objects() const;
        bool playerChanged() const;
        // The player branches are tracked separately from the world.
        bool update(
            const Render::Hierarchy& scene, Mode mode = Mode::World, std::uint64_t stars = 0, float opacity = 0.f);
    };
}

#endif
