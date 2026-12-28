#ifndef NUMIDIUM_COMPONENTS_SCENEUTIL_TEXTUREIMAGE_HPP
#define NUMIDIUM_COMPONENTS_SCENEUTIL_TEXTUREIMAGE_HPP

#include <components/render/texture.hpp>
#include <osg/Image>

namespace SceneUtil
{
    // Legacy scene nodes borrow immutable bytes. Only the view depends on the scene graph.
    osg::ref_ptr<osg::Image> textureImage(Render::TexturePtr texture);
    const Render::Texture* textureSource(const osg::Image& image);
}

#endif
