#ifndef NUMIDIUM_COMPONENTS_RENDER_ACTOR_HPP
#define NUMIDIUM_COMPONENTS_RENDER_ACTOR_HPP

#include <components/misc/boundingsphere.hpp>
#include <osg/Matrixf>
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
        std::optional<osg::Vec3f> mTranslation;
        std::optional<glm::dquat> mRotation;
        std::optional<float> mScale;
    };

    inline constexpr size_t NoParent = std::numeric_limits<size_t>::max();

    struct Joint
    {
        std::string mName;
        size_t mParent;
        osg::Matrixf mBind;
    };

    struct Attachment
    {
        std::string mModel;
        std::string mJoint;
        osg::Matrixf mOffset;
    };

    struct Skin
    {
        struct Bone
        {
            std::string mName;
            Misc::BoundingSphere mBoundSphere;
            osg::Matrixf mInvBindMatrix;
        };

        using Weight = std::pair<size_t, float>;
        using Weights = std::vector<Weight>;
        using Vertices = std::vector<std::uint32_t>;
        std::vector<Bone> mBones;
        std::vector<std::pair<Weights, Vertices>> mInfluences;
        osg::Matrixf mTransform;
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

        // OSG row vectors. Preserve all influences, including meshes with more than four per vertex.
        template <class Lookup>
        void palette(std::span<osg::Matrixf> output, const Lookup& lookup) const
        {
            if (output.size() != mBones.size())
                throw std::invalid_argument("Skin palette size does not match the bone count");
            for (size_t i = 0; i < mBones.size(); ++i)
            {
                if (const auto* pose = lookup(i))
                    output[i] = mBones[i].mInvBindMatrix * *pose;
                else
                    output[i].set(0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1);
            }
        }
    };

    // The neutral shape is absolute. Subsequent targets are relative offsets.
    inline void applyMorph(std::span<osg::Vec3f> output, std::span<const osg::Vec3f> offsets, float weight)
    {
        if (weight == 0)
            return;
        for (size_t i = 0; i < std::min(output.size(), offsets.size()); ++i)
            output[i] += offsets[i] * weight;
    }
}

#endif
