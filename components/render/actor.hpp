#ifndef NUMIDIUM_COMPONENTS_RENDER_ACTOR_HPP
#define NUMIDIUM_COMPONENTS_RENDER_ACTOR_HPP

#include <components/misc/boundingsphere.hpp>
#include <glm/mat4x4.hpp>
#include <glm/gtc/quaternion.hpp>

#include <algorithm>
#include <cstdint>
#include <limits>
#include <map>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <vector>

namespace Render
{
    // CPU math only. No scene graph objects, renderer handles or callbacks.
    struct KeyTransform
    {
        std::optional<glm::vec3> mTranslation;
        std::optional<glm::dquat> mRotation;
        std::optional<float> mScale;
    };

    inline constexpr size_t NoParent = std::numeric_limits<size_t>::max();

    struct Joint
    {
        std::string mName;
        size_t mParent;
        glm::mat4 mBind{ 1.f };
    };

    struct Attachment
    {
        std::string mModel;
        std::string mJoint;
        glm::mat4 mOffset{ 1.f };
    };

    struct Skin
    {
        struct Bone
        {
            std::string mName;
            Misc::BoundingSphere mBoundSphere;
            glm::mat4 mInvBindMatrix{ 1.f };
        };

        using Weight = std::pair<size_t, float>;
        using Weights = std::vector<Weight>;
        using Vertices = std::vector<std::uint32_t>;
        std::vector<Bone> mBones;
        std::vector<std::pair<Weights, Vertices>> mInfluences;
        glm::mat4 mTransform{ 1.f };
        std::string mRootBone;

        void setInfluences(const std::vector<Weights>& influences)
        {
            std::map<Weights, Vertices> influencesToVertices;
            for (size_t i = 0; i < influences.size(); i++)
                influencesToVertices[influences[i]].emplace_back(static_cast<Vertices::value_type>(i));
            influencesToVertices.erase(Weights());

            mInfluences.reserve(influencesToVertices.size());
            mInfluences.assign(influencesToVertices.begin(), influencesToVertices.end());
        }

        template <class Apply>
        void deform(std::span<const glm::mat4> pose, Apply&& apply) const
        {
            for (const auto& [weights, vertices] : mInfluences)
            {
                glm::mat4 matrix(0.f);
                for (const auto& [joint, weight] : weights)
                {
                    if (joint >= pose.size())
                        throw std::out_of_range("Invalid skin joint");
                    matrix += pose[joint] * weight;
                }
                matrix[3][3] = 1.f;
                for (auto vertex : vertices)
                    apply(vertex, matrix);
            }
        }

        // Preserve all influences, including meshes with more than four per vertex.
        template <class Lookup>
        void palette(std::span<glm::mat4> output, const Lookup& lookup) const
        {
            if (output.size() != mBones.size())
                throw std::invalid_argument("Skin palette size does not match the bone count");
            for (size_t i = 0; i < mBones.size(); ++i)
            {
                if (const auto pose = lookup(i))
                    output[i] = *pose * mBones[i].mInvBindMatrix;
                else
                {
                    output[i] = glm::mat4(0.f);
                    output[i][3][3] = 1.f;
                }
            }
        }
    };

    // The neutral shape is absolute. Subsequent targets are relative offsets.
    template <class Vertices, class Offsets>
    void applyMorph(Vertices& output, const Offsets& offsets, float weight)
    {
        if (weight == 0)
            return;
        for (size_t i = 0; i < std::min(output.size(), offsets.size()); ++i)
            output[i] += offsets[i] * weight;
    }
}

#endif
