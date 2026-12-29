#ifndef NUMIDIUM_COMPONENTS_SCENEUTIL_RENDERDATA_HPP
#define NUMIDIUM_COMPONENTS_SCENEUTIL_RENDERDATA_HPP

#include <components/render/scene.hpp>

#include <osg/Vec4f>
#include <osg/ref_ptr>

namespace osg
{
    class Geometry;
    class Image;
}

namespace SceneUtil
{
    class Material;

    void applyMesh(osg::Geometry& target, const Render::MeshView& mesh, std::span<const unsigned int> uvSets);
    void applyMaterial(Material& target, const Render::Material& material);
    osg::ref_ptr<osg::Image> createImage(const Render::ImageView& source, std::string_view filename);
    const char* textureName(Render::TextureRole role);
    osg::Vec4f toOsg(const Render::Color& color);
}

#endif
