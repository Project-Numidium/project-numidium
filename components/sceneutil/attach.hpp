#ifndef NUMIDIUM_COMPONENTS_SCENEUTIL_ATTACH_H
#define NUMIDIUM_COMPONENTS_SCENEUTIL_ATTACH_H

#include <string_view>

#include <osg/ref_ptr>

namespace osg
{
    class Node;
    class Group;
    class Quat;
}
namespace Resource
{
    class EditorSceneManager;
}

namespace SceneUtil
{

    struct PreparedPart
    {
        osg::Group* mParent;
        osg::ref_ptr<osg::Node> mRoot;
    };

    // Resolve the attachment point and clone the selected part without changing the actor.
    PreparedPart preparePart(osg::ref_ptr<const osg::Node> toAttach, osg::Group* master, std::string_view filter,
        osg::Group* attachNode, Resource::EditorSceneManager* sceneManager, const osg::Quat* attitude = nullptr);
}

#endif
