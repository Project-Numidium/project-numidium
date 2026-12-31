#ifndef NUMIDIUM_MWRENDER_VSGEXTERIOR_HPP
#define NUMIDIUM_MWRENDER_VSGEXTERIOR_HPP

#include "worldpresenter.hpp"

#include <array>
#include <vsg/app/Camera.h>
#include <vsg/core/Array.h>
#include <vsg/nodes/Group.h>
#include <vsg/state/ImageInfo.h>

namespace VFS
{
    class Manager;
}

namespace Resource
{
    class ImageManager;
}

namespace MWRender
{
    class VsgBounce;
    struct AuxiliaryViews;
    class VsgExterior
    {
        struct Impl;
        std::unique_ptr<Impl> mImpl;

    public:
        VsgExterior(
            const VFS::Manager& vfs, vsg::ref_ptr<vsg::vec4Array> lights, Resource::ImageManager* assets = nullptr);
        ~VsgExterior();
        vsg::ref_ptr<vsg::Group> enablePaging(
            vsg::ref_ptr<vsg::Camera> camera, PFN_vkCmdDrawIndexedIndirectCountKHR drawCount);
        void gather(VsgBounce& field) const;
        void prepare(const AuxiliaryViews& views, unsigned slot);
        void setFrame(unsigned mask, const ExteriorFrame& frame);
        bool hasTerrain() const;
        // First vector contains the grid origin, inverse spacing and width.
        static constexpr int mistWidth = 24;
        using MistGrid = std::array<vsg::vec4, 1 + mistWidth * mistWidth / 4>;
        const MistGrid& mistGrid(const vsg::dvec3& eye) const;
        void setLighting(const Render::LightingProfile& profile);
        vsg::vec4 sunScattering() const;
        float sunVisibility() const;
        vsg::vec4 moonlight() const;
        vsg::vec4 skyLight() const;
        void selectPages(const vsg::dvec3& eye, double referenceTime);
        struct Changes
        {
            bool mSky = false;
            bool mTerrain = false;
            bool mScenery = false;
        };
        Changes update(unsigned frame);
        vsg::ref_ptr<vsg::Group> sky() const;
        vsg::ref_ptr<vsg::Group> terrain() const;
        vsg::ref_ptr<vsg::Group> staticCasters() const;
        vsg::ref_ptr<vsg::Group> objects() const;
        vsg::ref_ptr<vsg::Group> casters() const;
        vsg::ref_ptr<vsg::ImageInfo> surfaceMap() const;
        vsg::ref_ptr<vsg::vec4Array> water() const;
        vsg::ref_ptr<vsg::Group> root() const;
    };
}

#endif
