#ifndef NUMIDIUM_MWRENDER_VSGBOUNCE_HPP
#define NUMIDIUM_MWRENDER_VSGBOUNCE_HPP

#include <components/render/lighting.hpp>
#include <vsg/core/Array.h>
#include <vsg/maths/mat4.h>
#include <vsg/nodes/Group.h>
#include <vsg/state/DescriptorBuffer.h>

#include <memory>

namespace MWRender
{
    struct BounceMesh
    {
        vsg::ref_ptr<vsg::vec3Array> mPositions;
        vsg::ref_ptr<vsg::ushortArray> mIndices;
        vsg::vec3 mAlbedo, mEmission;
    };

    // A world-anchored interior field, independent of the visibility list and camera rotation.
    class VsgBounce
    {
        struct Impl;
        std::unique_ptr<Impl> mImpl;

    public:
        VsgBounce();
        ~VsgBounce();
        vsg::ref_ptr<vsg::Group> commands() const;
        vsg::ref_ptr<vsg::DescriptorBuffer> field() const;
        void invalidate();
        void begin(const vsg::dvec3& eye, const Render::LightingProfile& profile);
        void geometry(const void* key, const BounceMesh& mesh, const vsg::dmat4& transform);
        void light(const vsg::dvec3& position, float radius, const vsg::vec4& power, const Render::LightOverride* spot,
            const vsg::vec3& direction);
        void finish(const Render::LightingProfile& profile, const vsg::dvec3& sun, const vsg::vec3& sunlight);
    };
}
#endif
