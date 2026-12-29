#ifndef NUMIDIUM_COMPONENTS_RENDER_RIG_HPP
#define NUMIDIUM_COMPONENTS_RENDER_RIG_HPP

#include "actor.hpp"

#include <components/misc/strings/algorithm.hpp>

#include <string_view>
#include <unordered_map>

namespace Render
{
    // Parent-first indices. Multiple roots and duplicate names are valid. The first match wins.
    class Rig
    {
    public:
        size_t add(Joint joint, bool searchable = true);
        size_t find(std::string_view name) const;
        const Joint& operator[](size_t index) const { return mJoints.at(index); }
        size_t size() const { return mJoints.size(); }

    private:
        std::vector<Joint> mJoints;
        std::unordered_map<std::string, size_t, Misc::StringUtils::CiHash, Misc::StringUtils::CiEqual> mNames;
    };

    // A pose samples only the joints used by attached skins and their ancestors.
    class RigPose
    {
    public:
        void reset(const Rig& rig);
        size_t bind(const Rig& rig, std::string_view name);
        const glm::mat4* matrix(size_t joint) const;

        template <class Sample>
        void update(const Rig& rig, unsigned frame, Sample&& sample)
        {
            if (mFrame == frame)
                return;
            for (const size_t i : mActive)
            {
                const size_t parent = rig[i].mParent;
                const glm::mat4 local = sample(i);
                mMatrices[i] = parent == NoParent ? local : mMatrices[parent] * local;
            }
            mFrame = frame;
        }

    private:
        std::vector<size_t> mActive;
        std::vector<glm::mat4> mMatrices;
        std::optional<unsigned> mFrame;
    };

    // Interpolate present channels only. Discrete scale changes can hide or reveal a part.
    KeyTransform blendKey(KeyTransform target, const glm::vec3& translation, const glm::dquat& rotation, float factor);
    glm::mat4 attachmentOffset(const glm::vec3& translation, const glm::quat& rotation, bool mirrored);

    struct Part
    {
        std::string_view mName;
        size_t mParent;
        bool mSkinned;
    };

    // Return each highest matching branch containing a matching skin once, in asset order.
    std::vector<size_t> selectParts(std::span<const Part> parts, std::string_view filter, std::string_view prefix);
}

#endif
