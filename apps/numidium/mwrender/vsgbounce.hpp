#ifndef NUMIDIUM_MWRENDER_VSGBOUNCE_HPP
#define NUMIDIUM_MWRENDER_VSGBOUNCE_HPP

#include <components/render/lighting.hpp>
#include <vsg/core/Array.h>
#include <vsg/maths/mat4.h>
#include <vsg/maths/sphere.h>
#include <vsg/nodes/Group.h>
#include <vsg/state/DescriptorBuffer.h>
#include <vsg/state/ImageInfo.h>

#include <memory>

namespace Render
{
    struct Mesh;
}

namespace MWRender
{
    struct BounceMesh
    {
        vsg::ref_ptr<vsg::vec3Array> mPositions;
        vsg::ref_ptr<vsg::ushortArray> mIndices;
        vsg::ref_ptr<vsg::uintArray> mWide;
        std::shared_ptr<const Render::Mesh> mNative;
        vsg::dsphere mSphere;
        vsg::vec3 mAlbedo{ .5f, .5f, .5f }, mEmission{};
    };

    // A world-anchored irradiance field, independent of the visibility list and camera rotation.
    class VsgBounce
    {
        struct Impl;
        std::unique_ptr<Impl> mImpl;

    public:
        static vsg::vec3 averageColour(const vsg::ImageInfo& image, float fallback);
        explicit VsgBounce(int quality);
        int quality() const;
        ~VsgBounce();
        vsg::ref_ptr<vsg::Group> commands() const;
        vsg::ref_ptr<vsg::DescriptorBuffer> field() const;
        void invalidate();
        void begin(const vsg::dvec3& eye, const Render::LightingProfile& profile, bool outside);
        void geometry(const void* key, const BounceMesh& mesh, const vsg::dmat4& transform);
        void light(const vsg::dvec3& position, float radius, const vsg::vec4& power, const Render::LightOverride* spot,
            const vsg::vec3& direction);
        // Local emission enters the indirect solve only, independently of the direct light budget.
        void emitter(const vsg::dvec3& position, float radius, const vsg::vec3& radiance);
        void finish(const Render::LightingProfile& profile, const vsg::dvec3& sun, const vsg::vec3& sunlight,
            const vsg::vec4& sky, const vsg::vec3& ambient);
    };
}
#endif
