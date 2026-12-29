#ifndef NUMIDIUM_COMPONENTS_SCENEUTIL_KEYFRAME_HPP
#define NUMIDIUM_COMPONENTS_SCENEUTIL_KEYFRAME_HPP

#include <components/resource/animation.hpp>
#include <components/sceneutil/textkeymap.hpp>

namespace SceneUtil
{
    struct KeyframeHolder
    {
        TextKeyMap mTextKeys;
        std::map<std::string, Resource::AnimationTrack> mTracks;
    };
}

#endif
