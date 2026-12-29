#ifndef NUMIDIUM_MWRENDER_VSGPIXELS_HPP
#define NUMIDIUM_MWRENDER_VSGPIXELS_HPP

#include <components/render/texture.hpp>
#include <vsg/core/Data.h>

namespace MWRender
{
    vsg::ref_ptr<vsg::Data> copyVsgPixels(const Render::Texture& source);
}

#endif
