#include "actorbindings.hpp"

#include "controllersource.hpp"

#include <components/resource/scenemodel.hpp>

#include <utility>

namespace SceneUtil
{
    ActorBindings::ActorBindings(std::shared_ptr<Resource::SceneModel> model)
        : mModel(std::move(model))
    {
        addBranch(mModel, {}, true);
    }

    float ActorBindings::trackTime(Index id, bool autoplay, double time, float clipTime) const
    {
        const auto& branch = mBranches.at(mNodeLocations.at(id.mSlot).first);
        if (autoplay && !branch.mForceClock)
            return static_cast<float>(time);
        return branch.mClock ? branch.mClock->getValue(time) : clipTime;
    }

    void ActorBindings::addBranch(std::shared_ptr<Resource::SceneModel> model, Index owner, bool base)
    {
        const auto key = base ? Render::NoParent : owner.mSlot;
        auto [it, inserted] = mBranches.try_emplace(key);
        if (!inserted)
            throw std::invalid_argument("Part already has a model");
        auto& branch = it->second;
        branch.mModel = std::move(model);
        const auto& nodes = branch.mModel->mScene.mNodes;
        const auto& names = branch.mModel->mNames;
        std::vector<Index> parents(nodes.size());
        branch.mNodes.reserve(nodes.size());
        for (size_t i = 0; i < nodes.size(); ++i)
        {
            const auto& node = nodes[i];
            const auto id
                = mScene.add(parents[i] ? parents[i] : owner, node.mLocal.value_or(glm::dmat4(1.)), node.mAbsolute);
            branch.mNodes.push_back(id);
            mOrder.push_back(id);
            mNodeLocations.emplace(id.mSlot, std::pair{ key, i });
            if (!names.at(i).empty())
                mGroups[names[i]].push_back(id);
            if (base && node.mId)
                mScene.bindRecord(static_cast<unsigned>(node.mId - 1), id);
            for (const auto& edge : node.mChildren)
            {
                if (edge.mIndex <= i || parents.at(edge.mIndex))
                    throw std::invalid_argument("Invalid native model parent");
                parents[edge.mIndex] = id;
            }
        }

        for (size_t i = 0; i < nodes.size(); ++i)
        {
            if (!nodes[i].mMesh || !nodes[i].mMesh->mSkin)
                continue;
            const auto& skin = *nodes[i].mMesh->mSkin;
            auto& binding = branch.mSkins.emplace_back();
            binding.mShape = i;
            // The skin already includes skeleton-space motion. Cancel the authored root once.
            binding.mCancel = parents[i];
            for (auto id = branch.mNodes[i]; id && id != owner; id = mScene.parent(id))
            {
                const auto& name = names[mNodeLocations.at(id.mSlot).second];
                if (!skin.mRootBone.empty() && Misc::StringUtils::ciEqual(name, skin.mRootBone))
                    binding.mCancel = id;
            }
            for (const auto& bone : skin.mBones)
            {
                Index joint;
                if (const auto group = mGroups.find(bone.mName); group != mGroups.end())
                    for (const auto id : group->second)
                    {
                        // Never bind a skin to a similarly named bone in an equipment file.
                        if (mNodeLocations.at(id.mSlot).first != Render::NoParent)
                            continue;
                        joint = id;
                        break;
                    }
                binding.mBones.push_back(joint);
            }
        }
        ++mRevision;
    }

    ActorBindings::Index ActorBindings::mount(
        Index parent, std::shared_ptr<Resource::SceneModel> model, const glm::dmat4& local)
    {
        if (!mModel || (parent && !mScene.contains(parent)) || !model)
            throw std::invalid_argument("Invalid native mount");
        const auto id = mScene.add(parent, local);
        mOrder.push_back(id);
        addBranch(std::move(model), id, false);
        return id;
    }

    ActorBindings::Index ActorBindings::find(std::string_view name, Index root) const
    {
        const auto it = mGroups.find(name);
        if (it != mGroups.end())
            for (const auto id : it->second)
            {
                if (root && !owns(root, id))
                    continue;
                const auto [key, slot] = mNodeLocations.at(id.mSlot);
                if (mBranches.at(key).mModel->mScene.mNodes[slot].mMask)
                    return id;
            }
        return {};
    }

    Resource::SceneModel* ActorBindings::partModel(Index id) const
    {
        if (!mScene.contains(id))
            return nullptr;
        if (auto it = mBranches.find(id.mSlot); it != mBranches.end())
            return it->second.mModel.get();
        return nullptr;
    }

    void ActorBindings::hide(Index id)
    {
        if (!mScene.contains(id))
            return;
        if (auto entry = mNodeLocations.find(id.mSlot); entry != mNodeLocations.end())
        {
            const auto [key, slot] = entry->second;
            mBranches.at(key).mModel->mScene.mNodes[slot].mMask = 0;
        }
    }

    // Publish one tree for the actor. A structural edit replaces the snapshot so a retained
    // frame never resolves a recycled slot against the old mesh or picking identity.
    std::shared_ptr<const Render::StaticModel> ActorBindings::presentation(
        float alpha, const Render::TexturePtr& glow, glm::vec3 color, const Render::TextureFrames& frames)
    {
        const bool rebuild = !mPresentation || mPresentedRevision != mRevision || mTransparent != (alpha < 1.f)
            || mGlowing != bool(glow);
        mTransparent = alpha < 1.f;
        mGlowing = bool(glow);
        if (rebuild)
        {
            mPresentation = std::make_shared<Resource::SceneModel>();
            mPresentation->mDynamicBounds = true;
            mPresentedRevision = mRevision;
            mOffsets.clear();
            for (const auto id : mOrder)
            {
                const auto it = mNodeLocations.find(id.mSlot);
                const bool mount = it == mNodeLocations.end();
                if (id.mSlot >= mOffsets.size())
                    mOffsets.resize(id.mSlot + 1, Render::NoParent);
                auto& nodes = mPresentation->mScene.mNodes;
                mOffsets[id.mSlot] = nodes.size();
                auto& target = nodes.emplace_back();
                if (mount)
                {
                    target.mLocal = mScene.local(id);
                    target.mAttachment = id;
                    mPresentation->mNames.emplace_back();
                }
                else
                {
                    const auto [key, slot] = it->second;
                    const auto& branch = mBranches.at(key);
                    const auto& source = branch.mModel->mScene.mNodes[slot];
                    target.mAbsolute = source.mAbsolute;
                    target.mMesh = source.mMesh;
                    if (source.mSurface)
                        target.mSurface = std::make_unique<Render::Surface>(*source.mSurface);
                    mPresentation->mNames.push_back(branch.mModel->mNames[slot]);
                }
                const auto parent = mScene.parent(id);
                const auto offset = parent ? mOffsets[parent.mSlot] : Render::NoParent;
                if (offset == Render::NoParent)
                    mPresentation->mScene.mRoots.push_back(mOffsets[id.mSlot]);
                else
                    nodes[offset].mChildren.push_back({ mOffsets[id.mSlot] });
            }
        }
        for (const auto& [key, branch] : mBranches)
        {
            // A procedural offset can move the mount without changing any file-local nodes.
            if (key != Render::NoParent)
            {
                auto& mount = mPresentation->mScene.mNodes[mOffsets[key]];
                mount.mLocal = mScene.local(mount.mAttachment);
            }
            const auto& sources = branch.mModel->mScene.mNodes;
            for (size_t i = 0; i < sources.size(); ++i)
            {
                const auto& source = sources[i];
                auto& target = mPresentation->mScene.mNodes[mOffsets[branch.mNodes[i].mSlot]];
                target.mLocal = source.mLocal;
                target.mMask = source.mMask;
                target.mLight = source.mLight;
                for (size_t j = 0; j < source.mChildren.size(); ++j)
                    target.mChildren[j].mEnabled = source.mChildren[j].mEnabled;
                if (source.mSurface && (source.mSurface->animated() || mTransparent || mGlowing))
                {
                    auto& surface = *target.mSurface;
                    surface = *source.mSurface;
                    if (mTransparent && surface.mColors)
                    {
                        surface.mBlend = true;
                        surface.mColors->mDiffuse.a *= alpha;
                    }
                    if (glow && target.mMesh)
                    {
                        surface.mEnvironment = glow;
                        surface.mEnvironmentTint = color;
                        surface.mEnvironmentFrames = frames;
                    }
                }
                if (target.mLight)
                    target.mLight->mColor *= alpha;
                if (source.mDeformation)
                {
                    if (!target.mDeformation)
                        target.mDeformation = std::make_unique<Render::Deformation>();
                    *target.mDeformation = *source.mDeformation;
                }
                if (source.mParticles)
                {
                    if (!target.mParticles)
                        target.mParticles = std::make_unique<std::vector<Render::Particle>>();
                    *target.mParticles = *source.mParticles;
                }
            }
        }
        mPresentation->updateBounds();
        return mPresentation;
    }

    void ActorBindings::setPartClock(Index handle, std::shared_ptr<ControllerSource> clock, bool force)
    {
        if (!mScene.contains(handle))
            return;
        if (auto it = mBranches.find(handle.mSlot); it != mBranches.end())
        {
            it->second.mClock = std::move(clock);
            it->second.mForceClock = force;
        }
    }

    const TextKeyMap* ActorBindings::textKeys(Index handle) const
    {
        if (auto it = mBranches.find(handle.mSlot); it != mBranches.end() && mScene.contains(handle))
            return &it->second.mModel->mTextKeys;
        return nullptr;
    }

    glm::dmat4 ActorBindings::branchMatrix(Index id, size_t owner) const
    {
        glm::dmat4 result(1.);
        for (; id && id.mSlot != owner; id = mScene.parent(id))
            result = mScene.local(id) * result;
        return result;
    }

    std::string_view ActorBindings::name(Index id) const
    {
        if (!mScene.contains(id))
            return {};
        if (auto it = mNodeLocations.find(id.mSlot); it != mNodeLocations.end())
            return mBranches.at(it->second.first).mModel->mNames[it->second.second];
        return {};
    }

    void ActorBindings::finishPose(double time, float clipTime)
    {
        for (auto& [owner, branch] : mBranches)
        {
            auto& model = *branch.mModel;
            const float local = branch.mClock ? branch.mClock->getValue(time) : clipTime;
            for (auto& track : model.mControllers)
            {
                const auto id = branch.mNodes[track.mIndex];
                auto& node = model.mScene.mNodes[track.mIndex];
                glm::dmat4 relative(1.);
                if (track.mTarget != Render::NoParent)
                {
                    const auto origin = mScene.transform(id);
                    relative = model.mScene.mNodes[track.mTarget].mMask && glm::determinant(origin) != 0.
                        ? glm::inverse(origin) * mScene.transform(branch.mNodes[track.mTarget])
                        : glm::dmat4(0.);
                }
                const auto before = node.mLocal;
                const float input = track.mAutoPlay && !branch.mForceClock ? static_cast<float>(time) : local;
                track.mSample(node, track.mClock.calculate(input), time, relative);
                if (before != node.mLocal && node.mLocal)
                    mScene.setLocal(id, *node.mLocal);
            }
            for (const auto& update : model.mUpdates)
                update(model, time);
            for (auto& morph : model.mMorphs)
                morph.sample(model.mScene.mNodes[morph.mIndex],
                    morph.mAutoPlay && !branch.mForceClock ? static_cast<float>(time) : local);

            for (const auto& binding : branch.mSkins)
            {
                auto& shape = model.mScene.mNodes[binding.mShape];
                const auto& skin = *shape.mMesh->mSkin;
                auto& palette = shape.mDeformation->mPose;
                glm::mat4 matrix;
                skin.palette(palette, [&](size_t i) -> const glm::mat4* {
                    if (!mScene.contains(binding.mBones[i]))
                        return nullptr;
                    matrix = glm::mat4(mScene.transform(binding.mBones[i]));
                    return &matrix;
                });
                const auto cancel = branchMatrix(binding.mCancel, owner);
                auto transform = mScene.local(branch.mNodes[binding.mShape]) * glm::dmat4(skin.mTransform);
                if (cancel != glm::dmat4(1.) && glm::determinant(cancel) != 0.)
                    transform *= glm::inverse(cancel);
                shape.mLocal = transform;
            }
        }
    }

    void ActorBindings::unmount(Index part)
    {
        if (!mScene.contains(part) || !mBranches.contains(part.mSlot))
            return;
        const auto removed = mScene.remove(part);
        // Detach nested mounts as well. Another consumer can still hold the removed mesh.
        for (auto id : removed)
        {
            const auto location = mNodeLocations.find(id.mSlot);
            if (location == mNodeLocations.end())
                continue;
            const auto [owner, slot] = location->second;
            const auto& name = mBranches.at(owner).mModel->mNames[slot];
            if (auto it = mGroups.find(name); it != mGroups.end())
            {
                std::erase(it->second, id);
                if (it->second.empty())
                    mGroups.erase(it);
            }
            mNodeLocations.erase(location);
        }
        for (auto id : removed)
            mBranches.erase(id.mSlot);
        std::erase_if(mOrder, [&](Index id) { return !mScene.contains(id); });
        ++mRevision;
    }

    bool ActorBindings::owns(Index root, Index descendant) const
    {
        if (!mScene.contains(descendant))
            return false;
        for (auto step = descendant; step; step = mScene.parent(step))
            if (step == root)
                return true;
        return false;
    }

    JointBindings ActorBindings::joints() const
    {
        JointBindings result;
            const auto& indices = mBranches.at(Render::NoParent).mNodes;
            for (size_t i = 0; i < indices.size(); ++i)
            {
                const auto id = indices[i];
                const auto parent = mScene.parent(id);
                const auto joint = parent ? mNodeLocations.at(parent.mSlot).second : Render::NoParent;
                result.mRig.add({ mModel->mNames.at(i), joint, glm::mat4(mScene.local(id)) });
                result.mIndices.push_back(id);
            }
        return result;
    }

    void ActorBindings::publish(Index id, const glm::dmat4& matrix)
    {
        mScene.setLocal(id, matrix);
        if (const auto it = mNodeLocations.find(id.mSlot); it != mNodeLocations.end())
        {
            const auto [owner, slot] = it->second;
            mBranches.at(owner).mModel->mScene.mNodes[slot].mLocal = matrix;
        }
    }
}
