#ifndef NUMIDIUM_MWRENDER_ANIMBLENDCONTROLLER_H
#define NUMIDIUM_MWRENDER_ANIMBLENDCONTROLLER_H

#include <components/render/rig.hpp>

#include <memory>

namespace Resource
{
    class AnimationTrack;
}

namespace SceneUtil
{
    class ActorBindings;
    class AnimBlendRules;
    class ControllerSource;
}

namespace MWRender
{
    class RotateController;
    struct AnimBlendStateData
    {
        std::string mGroupname;
        std::string mStartKey;
    };

    // Per-actor track bindings. Changing a clip keeps blend history, replacing the model drops it.
    class AnimationPose
    {
    public:
        explicit AnimationPose(SceneUtil::ActorBindings& bindings);
        ~AnimationPose();
        void clearTracks();
        void bind(Render::SceneIndex index, std::shared_ptr<const Resource::AnimationTrack> track,
            std::shared_ptr<SceneUtil::ControllerSource> clock, const AnimBlendStateData& state,
            const SceneUtil::AnimBlendRules* rules, bool accumulate);
        std::shared_ptr<RotateController> rotate(Render::SceneIndex index, bool requireTrack);
        void update(double time, const glm::vec3& accumulate, float clipTime = 0.f);

    private:
        struct Impl;
        std::unique_ptr<Impl> mImpl;
    };
}

#endif
