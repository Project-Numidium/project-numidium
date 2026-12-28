#ifndef NUMIDIUM_COMPONENTS_SCENEUTIL_COLLADASCENE_HPP
#define NUMIDIUM_COMPONENTS_SCENEUTIL_COLLADASCENE_HPP

#include <components/vfs/pathutil.hpp>
#include <osg/ref_ptr>

namespace osg
{
    class Node;
}
namespace Resource
{
    class ImageManager;
}
namespace Asset
{
    struct Collada;
}

namespace SceneUtil
{
    osg::ref_ptr<osg::Node> instantiateCollada(
        const Asset::Collada& asset, VFS::Path::NormalizedView path, Resource::ImageManager& images);
}

#endif
