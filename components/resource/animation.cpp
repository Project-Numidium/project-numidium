#include "animation.hpp"

#include <components/asset/collada.hpp>
#include <components/misc/convert.hpp>
#include <components/misc/strings/algorithm.hpp>
#include <components/misc/strings/conversion.hpp>

#include <assimp/scene.h>

#include <algorithm>
#include <set>

namespace Resource
{
    namespace
    {
        template <class Key, class Value>
        Value sample(const Key* keys, unsigned count, double time, Value fallback)
        {
            if (!count)
                return fallback;
            const auto* next
                = std::upper_bound(keys, keys + count, time, [](double t, const Key& key) { return t < key.mTime; });
            if (next == keys)
                return keys->mValue;
            const auto& previous = next[-1];
            if (next == keys + count)
                return previous.mValue;
            const float t = static_cast<float>((time - previous.mTime) / (next->mTime - previous.mTime));
            if constexpr (std::is_same_v<Value, aiQuaternion>)
            {
                aiQuaternion result;
                aiQuaternion::Interpolate(result, previous.mValue, next->mValue, t);
                return result.Normalize();
            }
            else
                return previous.mValue * (1 - t) + next->mValue * t;
        }

    }

    std::shared_ptr<const Clips> readClips(const Asset::Collada& asset)
    {
        const auto& scene = *asset.mScene;
        if (!scene.mRootNode)
            throw std::runtime_error("Collada animation has no root");
        const auto& root = *scene.mRootNode;
        auto clips = std::make_shared<Clips>();
        for (unsigned a = 0; a < scene.mNumAnimations; ++a)
        {
            const auto& input = *scene.mAnimations[a];
            auto& clip = clips->emplace_back();
            const double rate = input.mTicksPerSecond > 0 ? input.mTicksPerSecond : 1;
            for (unsigned i = 0; i < input.mNumChannels; ++i)
            {
                const auto& source = *input.mChannels[i];
                auto* node = root.FindNode(source.mNodeName);
                if (!node)
                    continue;
                aiVector3D scale, position;
                aiQuaternion rotation;
                node->mTransformation.Decompose(scale, rotation, position);
                std::set<double> times;
                for (unsigned j = 0; j < source.mNumPositionKeys; ++j)
                    times.insert(source.mPositionKeys[j].mTime);
                for (unsigned j = 0; j < source.mNumRotationKeys; ++j)
                    times.insert(source.mRotationKeys[j].mTime);
                for (unsigned j = 0; j < source.mNumScalingKeys; ++j)
                    times.insert(source.mScalingKeys[j].mTime);
                if (times.empty())
                    continue;
                auto& channel = clip.mChannels[Misc::StringUtils::underscoresToSpaces(source.mNodeName.C_Str())];
                channel.reserve(times.size());
                for (double time : times)
                {
                    const auto p = sample(source.mPositionKeys, source.mNumPositionKeys, time, position);
                    const auto q = sample(source.mRotationKeys, source.mNumRotationKeys, time, rotation);
                    const auto s = sample(source.mScalingKeys, source.mNumScalingKeys, time, scale);
                    const float t = static_cast<float>(time / rate);
                    channel.emplace_back(
                        t, TransformSample{ { p.x, p.y, p.z }, { q.w, q.x, q.y, q.z }, { s.x, s.y, s.z } });
                    clip.mStop = std::max(clip.mStop, t);
                }
            }
        }
        return clips;
    }

    std::optional<TransformSample> AnimationTrack::Channel::sample(float time) const
    {
        for (const auto& clip : *mClips)
        {
            if (time < clip.mStart || time > clip.mStop)
                continue;
            const auto found = clip.mChannels.find(mName);
            if (found == clip.mChannels.end() || found->second.empty())
                return std::nullopt;
            const auto& keys = found->second;
            const float local = time - clip.mStart;
            const auto next = std::ranges::upper_bound(keys, local, {}, [](const auto& key) { return key.first; });
            if (next == keys.begin())
                return next->second;
            const auto& [start, a] = next[-1];
            if (next == keys.end())
                return a;
            const auto& [end, b] = *next;
            const auto t = (local - start) / (end - start);
            return TransformSample{ glm::mix(a.mTranslation, b.mTranslation, t),
                glm::slerp(a.mRotation, b.mRotation, double(t)), glm::mix(a.mScale, b.mScale, t) };
        }
        return std::nullopt;
    }

    AnimationTrack::AnimationTrack(const Nif::NiKeyframeController* controller)
        : mTrack(Nif::TransformTrack(controller))
        , mClock(std::in_place, controller)
    {
    }

    AnimationTrack::AnimationTrack(const Nif::NiKeyframeData& keys)
        : mTrack(Nif::TransformTrack(keys))
    {
    }

    AnimationTrack::AnimationTrack(std::shared_ptr<const Clips> clips, std::string name)
        : mTrack(Channel{ std::move(clips), std::move(name) })
    {
    }

    Render::KeyTransform AnimationTrack::sample(float time, glm::dvec3& scale) const
    {
        if (const auto* nif = std::get_if<Nif::TransformTrack>(&mTrack))
            return nif->sample(mClock ? mClock->calculate(time) : time);
        if (const auto sample = std::get<Channel>(mTrack).sample(time))
        {
            scale = sample->mScale;
            return { sample->mTranslation, sample->mRotation, std::nullopt };
        }
        return {};
    }

    glm::vec3 AnimationTrack::translation(float time) const
    {
        // Root motion is measured in clip time, before applying the NIF cycle mode.
        if (const auto* nif = std::get_if<Nif::TransformTrack>(&mTrack))
            return Misc::Convert::toGlm(nif->getTranslation(time));
        const auto sample = std::get<Channel>(mTrack).sample(time);
        return sample ? sample->mTranslation : glm::vec3(0.f);
    }
}
