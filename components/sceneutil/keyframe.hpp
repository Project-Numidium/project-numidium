#ifndef NUMIDIUM_COMPONENTS_SCENEUTIL_KEYFRAME_HPP
#define NUMIDIUM_COMPONENTS_SCENEUTIL_KEYFRAME_HPP

#include <components/render/actor.hpp>
#include <map>
#include <optional>

#include <osg/Object>

#include <components/sceneutil/controller.hpp>
#include <components/sceneutil/textkeymap.hpp>

namespace SceneUtil
{
    class KeyframeController : public SceneUtil::Controller, public virtual osg::Object
    {
    public:
        KeyframeController() {}

        KeyframeController(const KeyframeController& copy, const osg::CopyOp& copyop)
            : SceneUtil::Controller(copy)
        {
        }

        using KfTransform = Render::KeyTransform;

        virtual osg::Vec3f getTranslation(float time) const { return osg::Vec3f(); }
    };

    /// Wrapper object containing the animation track and its KeyframeControllers.
    struct KeyframeHolder
    {
        TextKeyMap mTextKeys;

        /// Controllers mapped to node name.
        using KeyframeControllerMap = std::map<std::string, osg::ref_ptr<const KeyframeController>>;
        KeyframeControllerMap mKeyframeControllers;
    };

}

#endif
