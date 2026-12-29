#ifndef NUMIDIUM_COMPONENTS_RENDER_RIG_HPP
#define NUMIDIUM_COMPONENTS_RENDER_RIG_HPP

#include "actor.hpp"

#include <components/misc/strings/algorithm.hpp>

#include <string_view>
#include <unordered_map>

namespace Render
{
    // A handle identifies one occurrence, including when two parts share a mesh.
    struct SceneIndex
    {
        size_t mSlot = NoParent;
        std::uint64_t mGeneration = 0;
        bool operator==(const SceneIndex&) const = default;
        explicit operator bool() const { return mSlot != NoParent; }
    };

    // Parent links and local matrices are authoritative for animation, mounted parts and collision.
    // A removed slot may be reused, but a stale handle must never resolve to its replacement.
    class ActorScene
    {
    public:
        SceneIndex add(SceneIndex parent, glm::dmat4 local, bool absolute = false);
        bool contains(SceneIndex index) const;
        SceneIndex parent(SceneIndex index) const;
        std::span<const SceneIndex> children(SceneIndex index) const { return get(index).mChildren; }
        void setLocal(SceneIndex index, const glm::dmat4& local);
        const glm::dmat4& local(SceneIndex index) const;
        glm::dmat4 transform(SceneIndex index) const;
        std::vector<SceneIndex> remove(SceneIndex root);
        void bindRecord(unsigned record, SceneIndex index);
        SceneIndex record(unsigned record) const;

    private:
        struct Node
        {
            SceneIndex mParent;
            std::vector<SceneIndex> mChildren;
            glm::dmat4 mLocal{ 1. };
            std::uint64_t mGeneration = 0;
            std::optional<unsigned> mRecord;
            bool mAbsolute = false;
        };
        std::vector<Node> mNodes;
        std::vector<size_t> mFree;
        std::unordered_map<unsigned, SceneIndex> mRecords;
        std::uint64_t mNext = 1;
        const Node& get(SceneIndex index) const;
    };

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
