#ifndef NUMIDIUM_MWRENDER_VSGEXTERIOR_HPP
#define NUMIDIUM_MWRENDER_VSGEXTERIOR_HPP

#include "interiorscene.hpp"

#include <vsg/app/Camera.h>
#include <vsg/core/Array.h>
#include <vsg/nodes/Group.h>
#include <vsg/state/ImageInfo.h>

namespace VFS
{
    class Manager;
}

namespace MWRender
{
    struct AuxiliaryViews;
    class VsgExterior
    {
        struct Impl;
        std::unique_ptr<Impl> mImpl;

    public:
        VsgExterior(const VFS::Manager& vfs, vsg::ref_ptr<vsg::vec4Array> lights);
        ~VsgExterior();
        vsg::ref_ptr<vsg::Group> enablePaging(
            vsg::ref_ptr<vsg::Camera> camera, PFN_vkCmdDrawIndexedIndirectCountKHR drawCount);
        void prepare(const AuxiliaryViews& views, unsigned slot);
        void setFrame(unsigned mask, const ExteriorFrame& frame);
        bool hasTerrain() const;
        void selectPages(const vsg::dvec3& eye, double referenceTime);
        bool update(unsigned frame);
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
