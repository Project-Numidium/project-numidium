#ifndef NUMIDIUM_MWRENDER_VSGACTORS_HPP
#define NUMIDIUM_MWRENDER_VSGACTORS_HPP

#include <memory>
#include <span>
#include <vsg/core/Array.h>
#include <vsg/nodes/Group.h>

namespace osg
{
    class Group;
    class Camera;
    class Geometry;
    class FrameStamp;
}

namespace MWRender
{
    vsg::ref_ptr<vsg::uintArray> triangleIndices(const osg::Geometry& geom, unsigned count);

    class VsgActors
    {
        struct Impl;
        std::unique_ptr<Impl> mImpl;

    public:
        explicit VsgActors(vsg::ref_ptr<vsg::vec4Array> lights);
        ~VsgActors();
        void setRoots(osg::Camera& camera, std::span<osg::Group* const> roots);
        void setStarField(osg::Group* root, float opacity);
        void setPreview(osg::Group& root);
        void setPages(std::span<osg::Group* const> roots, unsigned mask);
        vsg::ref_ptr<vsg::Group> root() const;
        vsg::ref_ptr<vsg::Group> characters() const;
        vsg::ref_ptr<vsg::Group> player() const;
        vsg::ref_ptr<vsg::Group> firstPerson() const;
        vsg::ref_ptr<vsg::Group> objects() const;
        // True only when the set of drawable parts changed and needs compilation.
        bool update(unsigned int frame, osg::FrameStamp* simulation = nullptr);
    };
}

#endif
