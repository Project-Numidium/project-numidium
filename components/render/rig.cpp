#include "rig.hpp"

namespace Render
{
    size_t Rig::add(Joint joint, bool searchable)
    {
        const size_t index = mJoints.size();
        if (joint.mParent != NoParent && joint.mParent >= index)
            throw std::invalid_argument("Joint parent must precede its child");
        if (searchable)
            mNames.try_emplace(joint.mName, index);
        mJoints.push_back(std::move(joint));
        return index;
    }

    size_t Rig::find(std::string_view name) const
    {
        const auto it = mNames.find(name);
        return it == mNames.end() ? NoParent : it->second;
    }

    void RigPose::reset(const Rig& rig)
    {
        mActive.clear();
        mMatrices.assign(rig.size(), glm::mat4(1.f));
        mFrame.reset();
    }

    size_t RigPose::bind(const Rig& rig, std::string_view name)
    {
        const size_t joint = rig.find(name);
        for (size_t i = joint; i != NoParent; i = rig[i].mParent)
        {
            const auto it = std::lower_bound(mActive.begin(), mActive.end(), i);
            if (it != mActive.end() && *it == i)
                break;
            mActive.insert(it, i);
            mFrame.reset();
        }
        return joint;
    }

    const glm::mat4* RigPose::matrix(size_t joint) const
    {
        return joint == NoParent ? nullptr : &mMatrices.at(joint);
    }

    KeyTransform blendKey(KeyTransform target, const glm::vec3& translation, const glm::dquat& rotation, float factor)
    {
        if (target.mTranslation)
            target.mTranslation = glm::mix(translation, *target.mTranslation, factor);
        if (target.mRotation)
            target.mRotation = glm::slerp(rotation, *target.mRotation, static_cast<double>(factor));
        return target;
    }

    glm::mat4 attachmentOffset(const glm::vec3& translation, const glm::quat& rotation, bool mirrored)
    {
        glm::mat4 offset = glm::mat4_cast(rotation);
        if (mirrored)
            offset[0] = -offset[0];
        offset[3] = glm::vec4(translation, 1.f);
        return offset;
    }

    std::vector<size_t> selectParts(std::span<const Part> parts, std::string_view filter, std::string_view prefix)
    {
        std::vector<size_t> roots(parts.size(), NoParent);
        std::vector<bool> selected(parts.size());
        for (size_t i = 0; i < parts.size(); ++i)
        {
            const auto& [name, parent, skinned] = parts[i];
            if (parent != NoParent && parent >= i)
                throw std::invalid_argument("Part parent must precede its child");
            if (!Misc::StringUtils::ciStartsWith(name, filter)
                && !(Misc::StringUtils::ciStartsWith(name, prefix)
                    && Misc::StringUtils::ciStartsWith(name.substr(prefix.size()), filter)))
                continue;
            roots[i] = parent != NoParent && roots[parent] != NoParent ? roots[parent] : i;
            if (skinned)
                selected[roots[i]] = true;
        }

        std::vector<size_t> result;
        for (size_t i = 0; i < selected.size(); ++i)
            if (selected[i])
                result.push_back(i);
        return result;
    }
}
