#ifndef NUMIDIUM_COMPONENTS_RESOURCE_ANIMATION_HPP
#define NUMIDIUM_COMPONENTS_RESOURCE_ANIMATION_HPP

#include <components/nif/animation.hpp>

#include <memory>
#include <variant>

namespace Asset
{
    struct Collada;
}

namespace Resource
{
    // Assimp channels retain their authored times, including non-uniform scale.
    struct TransformSample
    {
        glm::vec3 mTranslation{};
        glm::dquat mRotation{ 1., 0., 0., 0. };
        glm::vec3 mScale{ 1.f };
    };

    struct TransformClip
    {
        float mStart = 0;
        float mStop = 0;
        std::map<std::string, std::vector<std::pair<float, TransformSample>>, std::less<>> mChannels;
    };
    using Clips = std::vector<TransformClip>;
    std::shared_ptr<const Clips> readClips(const Asset::Collada& asset);

    // The native NIF interpolators cache their last interval. Give each player its own
    // cursor while sharing immutable key buffers and imported clips.
    class AnimationTrack
    {
    public:
        explicit AnimationTrack(const Nif::NiKeyframeController* controller);
        explicit AnimationTrack(const Nif::NiKeyframeData& keys);
        AnimationTrack(std::shared_ptr<const Clips> clips, std::string name);

        Render::KeyTransform sample(float time, glm::dvec3& scale) const;
        glm::vec3 translation(float time) const;

    private:
        struct Channel
        {
            std::shared_ptr<const Clips> mClips;
            std::string mName;
            std::optional<TransformSample> sample(float time) const;
        };
        std::variant<Nif::TransformTrack, Channel> mTrack;
        std::optional<Nif::ControllerTime> mClock;
    };
}

#endif
