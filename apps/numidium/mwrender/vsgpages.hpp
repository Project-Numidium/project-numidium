#ifndef NUMIDIUM_MWRENDER_VSGPAGES_HPP
#define NUMIDIUM_MWRENDER_VSGPAGES_HPP

#include <vsg/app/Camera.h>
#include <vsg/nodes/Bin.h>
#include <vsg/nodes/Group.h>
#include <vsg/state/DescriptorBuffer.h>
#include <vsg/state/ImageInfo.h>
#include <vsg/state/PipelineLayout.h>
#include <vsg/state/StateCommand.h>

#include <array>
#include <memory>
#include <span>

namespace Render
{
    struct Mesh;
}

namespace MWRender
{
    vsg::ref_ptr<vsg::Bin> makeBlendBin();
    struct AuxiliaryViews;
    struct PageMaterial
    {
        std::array<vsg::vec4, 7> mData;
        std::array<vsg::ref_ptr<vsg::ImageInfo>, 4> mTextures;
    };

    struct PageInstance
    {
        std::shared_ptr<const Render::Mesh> mGeometry;
        vsg::ref_ptr<vsg::StateCommand> mBinding;
        std::shared_ptr<const PageMaterial> mMaterial;
        vsg::dmat4 mTransform;
        uint64_t mRegion = 0;
        unsigned mBlend = 0;
        bool mSolid = false;
        bool mFoliage = false;
        bool mFacing = false;
    };

    // Page geometry is immutable until the terrain selection changes.
    class VsgPages
    {
        struct Impl;
        std::unique_ptr<Impl> mImpl;

    public:
        VsgPages(vsg::ref_ptr<vsg::Camera> camera, vsg::ref_ptr<vsg::PipelineLayout> layout,
            vsg::ref_ptr<vsg::DescriptorBuffer> lights, PFN_vkCmdDrawIndexedIndirectCountKHR drawCount);
        ~VsgPages();
        void shareGeometry(const VsgPages& source);
        void build(
            std::span<const PageInstance* const> placements, vsg::Group& root, vsg::Group& casters, vsg::Group& moving);
        void prepare(const AuxiliaryViews& views, unsigned slot);
        vsg::ref_ptr<vsg::Group> compute() const;
    };
}
#endif
