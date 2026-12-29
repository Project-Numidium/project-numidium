#include "actorbindings.hpp"

#include "controller.hpp"
#include "positionattitudetransform.hpp"
#include "riggeometry.hpp"
#include "riggeometryosgaextension.hpp"
#include "util.hpp"

#include <components/misc/convert.hpp>
#include <components/resource/scenemodel.hpp>

#include <osgAnimation/Bone>

#include <unordered_set>
#include <utility>

namespace SceneUtil
{
    namespace
    {
        // Traverse the simulation inputs in file order, including inactive switch children.
        // The caller supplies the parent index to pass down, or nullopt to prune a branch.
        template <class Node, class Visit>
        void scan(Node& root, Visit&& visit, bool includeMasked = false)
        {
            struct Entry
            {
                Node* mNode;
                size_t mIndex;
                unsigned mNext = 0;
            };
            std::vector<Entry> stack;
            std::unordered_set<Node*> path;
            const auto enter = [&](Node& node, size_t parent) {
                if ((!includeMasked && !node.getNodeMask()) || path.contains(&node))
                    return;
                if (const auto index = visit(node, parent); index && node.asGroup())
                {
                    path.insert(&node);
                    stack.push_back({ &node, *index });
                }
            };
            enter(root, Render::NoParent);
            while (!stack.empty())
            {
                auto& top = stack.back();
                auto* group = top.mNode->asGroup();
                if (top.mNext < group->getNumChildren())
                    enter(*group->getChild(top.mNext++), top.mIndex);
                else
                {
                    path.erase(top.mNode);
                    stack.pop_back();
                }
            }
        }
    }

    namespace
    {
        glm::dmat4 localMatrix(const osg::Node& node)
        {
            osg::Matrixd local;
            if (const auto* transform = node.asTransform())
                transform->computeLocalToWorldMatrix(local, nullptr);
            return Misc::Convert::toGlmDouble(local);
        }
    }

    ActorBindings::ActorBindings(std::shared_ptr<Resource::SceneModel> model)
        : mModel(std::move(model))
    {
        addBranch(mModel, {}, true);
    }

    float ActorBindings::trackTime(Index id, bool autoplay, double time, float clipTime) const
    {
        const auto& branch = mBranches.at(mNative.at(id.mSlot).first);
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
            if (id.mSlot >= mSources.size())
                mSources.resize(id.mSlot + 1);
            mNative.emplace(id.mSlot, std::pair{ key, i });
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
                const auto& name = names[mNative.at(id.mSlot).second];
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
                        if (auto entry = mNative.find(id.mSlot); entry != mNative.end())
                        {
                            if (entry->second.first != Render::NoParent)
                                continue;
                        }
                        else if (!dynamic_cast<osg::MatrixTransform*>(node(id)))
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
        if (id.mSlot >= mSources.size())
            mSources.resize(id.mSlot + 1);
        mMounts.emplace(id.mSlot, parent);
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
                if (const auto entry = mNative.find(id.mSlot); entry != mNative.end())
                {
                    const auto [key, slot] = entry->second;
                    if (mBranches.at(key).mModel->mScene.mNodes[slot].mMask)
                        return id;
                }
                else if (auto* source = node(id); source && source->asGroup() && source->getNodeMask())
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
        if (auto entry = mNative.find(id.mSlot); entry != mNative.end())
        {
            const auto [key, slot] = entry->second;
            mBranches.at(key).mModel->mScene.mNodes[slot].mMask = 0;
        }
        if (auto* source = node(id))
            source->setNodeMask(0);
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
            mOffsets.assign(mSources.size(), Render::NoParent);
            for (const auto id : mOrder)
            {
                const auto it = mNative.find(id.mSlot);
                const bool mount = it == mNative.end() && mBranches.contains(id.mSlot);
                if (!mount && it == mNative.end())
                    continue;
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
        if (auto it = mNative.find(id.mSlot); it != mNative.end())
            return mBranches.at(it->second.first).mModel->mNames[it->second.second];
        if (auto* source = node(id))
            return source->getName();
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

    ActorBindings::ActorBindings(osg::Node& root)
    {
        append(root, {});
    }

    ActorBindings::Index ActorBindings::append(osg::Node& root, Index owner)
    {
        const size_t start = mOrder.size();
        scan(
            root,
            [&](osg::Node& node, size_t parent) -> std::optional<size_t> {
                const auto* transform = node.asTransform();
                const auto id = mScene.add(parent == Render::NoParent ? owner : mOrder[parent], localMatrix(node),
                    transform && transform->getReferenceFrame() != osg::Transform::RELATIVE_RF);
                if (id.mSlot >= mSources.size())
                    mSources.resize(id.mSlot + 1);
                mSources[id.mSlot] = &node;
                mIndices.try_emplace(&node, id);
                mOrder.push_back(id);
                if (node.asGroup() && !node.getName().empty())
                    mGroups[node.getName()].push_back(id);
                unsigned record = 0;
                // Record numbers are local to a file. Equipment cannot replace the actor's collision targets.
                if (!owner && node.getUserValue("recordIndex", record))
                    mScene.bindRecord(record, id);
                return mOrder.size() - 1;
            },
            true);
        ++mRevision;
        return mOrder.at(start);
    }

    ActorBindings::Index ActorBindings::mount(osg::Group& parent, osg::Node& part)
    {
        const auto owner = index(parent);
        if (!owner)
            throw std::invalid_argument("Missing actor attachment parent");
        if (index(part))
            throw std::invalid_argument("Actor part is already mounted");
        const auto id = append(part, owner);
        mMounts.emplace(id.mSlot, owner);
        if (!parent.addChild(&part))
        {
            unmount(id);
            throw std::runtime_error("Cannot attach actor part");
        }
        return id;
    }

    void ActorBindings::unmount(Index part)
    {
        if (!mScene.contains(part) || !mMounts.contains(part.mSlot))
            return;
        const auto removed = mScene.remove(part);
        // Detach nested mounts as well. Another consumer can still hold the removed mesh.
        for (auto id : removed)
        {
            if (const auto it = mMounts.find(id.mSlot); it != mMounts.end())
            {
                if (auto& source = mSources[id.mSlot]; source)
                    mSources[it->second.mSlot]->asGroup()->removeChild(source);
                mMounts.erase(it);
            }
        }
        for (auto id : removed)
        {
            auto& source = mSources[id.mSlot];
            if (mBranches.contains(id.mSlot))
                continue;
            auto native = mNative.find(id.mSlot);
            const auto& name = native == mNative.end()
                ? source->getName()
                : mBranches.at(native->second.first).mModel->mNames[native->second.second];
            if (auto it = mGroups.find(name); it != mGroups.end())
            {
                std::erase(it->second, id);
                if (it->second.empty())
                    mGroups.erase(it);
            }
            if (native != mNative.end())
                mNative.erase(native);
            if (source && index(*source) == id)
                mIndices.erase(source.get());
            source = nullptr;
        }
        for (auto id : removed)
            mBranches.erase(id.mSlot);
        std::erase_if(mOrder, [&](Index id) { return !mScene.contains(id); });
        ++mRevision;
    }

    void ActorBindings::visitControllers(Index root, ControllerVisitor& visitor) const
    {
        if (!mScene.contains(root))
            return;
        std::vector<Index> pending{ root };
        while (!pending.empty())
        {
            const auto id = pending.back();
            pending.pop_back();
            if (auto* source = node(id))
                visitor.visitControllers(*source);
            const auto children = mScene.children(id);
            pending.insert(pending.end(), children.rbegin(), children.rend());
        }
    }

    ActorBindings::Index ActorBindings::index(const osg::Node& node) const
    {
        const auto it = mIndices.find(&node);
        return it == mIndices.end() ? Index{} : it->second;
    }

    osg::Node* ActorBindings::node(Index id) const
    {
        return mScene.contains(id) ? mSources[id.mSlot].get() : nullptr;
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

    osg::Group* ActorBindings::group(std::string_view name, Index root) const
    {
        auto* source = node(find(name, root));
        return source ? source->asGroup() : nullptr;
    }

    JointBindings ActorBindings::joints(bool bonesOnly) const
    {
        JointBindings result;
        if (mModel)
        {
            const auto& indices = mBranches.at(Render::NoParent).mNodes;
            for (size_t i = 0; i < indices.size(); ++i)
            {
                const auto id = indices[i];
                const auto parent = mScene.parent(id);
                const auto joint = native(parent) ? mNative.at(parent.mSlot).second : Render::NoParent;
                result.mRig.add({ mModel->mNames.at(i), joint, glm::mat4(mScene.local(id)) });
                result.mIndices.push_back(id);
            }
            return result;
        }
        std::vector<size_t> parents(mSources.size(), Render::NoParent);
        std::vector<bool> hidden(mSources.size());
        for (const auto id : mOrder)
        {
            const auto parent = mScene.parent(id);
            auto* source = node(id);
            if (native(id))
                continue;
            hidden[id.mSlot] = !source->getNodeMask() || (parent && hidden[parent.mSlot]);
            if (hidden[id.mSlot])
                continue;
            const auto joint = parent ? parents[parent.mSlot] : Render::NoParent;
            if (auto* transform = dynamic_cast<osg::MatrixTransform*>(source))
            {
                result.mSources.push_back(transform);
                result.mIndices.push_back(id);
                parents[id.mSlot] = result.mRig.add({ source->getName(), joint, glm::mat4(mScene.local(id)) },
                    !bonesOnly || dynamic_cast<osgAnimation::Bone*>(source));
            }
            else
                parents[id.mSlot] = joint;
        }
        return result;
    }

    void ActorBindings::publish(Index id, const glm::dmat4& matrix)
    {
        mScene.setLocal(id, matrix);
        if (const auto it = mNative.find(id.mSlot); it != mNative.end())
        {
            const auto [owner, slot] = it->second;
            mBranches.at(owner).mModel->mScene.mNodes[slot].mLocal = matrix;
            return;
        }
        auto* target = node(id)->asTransform()->asMatrixTransform();
        target->setMatrix(osg::Matrixd(&matrix[0][0]));
    }

    NodeMap mapJoints(const JointBindings& bindings)
    {
        NodeMap result;
        for (size_t i = 0; i < bindings.mSources.size(); ++i)
        {
            const auto& name = bindings.mRig[i].mName;
            if (bindings.mRig.find(name) == i)
                result.emplace(name, bindings.mSources[i]);
        }
        return result;
    }

    namespace
    {
        void prune(osg::Node& root, std::optional<std::string_view> prefix)
        {
            struct Edge
            {
                osg::Node* mNode;
                size_t mParent;
            };
            std::vector<Edge> edges;
            std::vector<size_t> remove;
            scan(root, [&](osg::Node& node, size_t parent) -> std::optional<size_t> {
                const size_t index = edges.size();
                edges.push_back({ &node, parent });
                if (node.asDrawable() && parent != Render::NoParent)
                {
                    if (prefix && !Misc::StringUtils::ciStartsWith(node.getName(), *prefix))
                        return std::nullopt;
                    // A static transform containing only the removed shape can be dropped with it.
                    const auto* group = edges[parent].mNode->asGroup();
                    const bool dropParent = !prefix && edges[parent].mParent != Render::NoParent
                        && group->getNumChildren() == 1 && group->getDataVariance() == osg::Object::STATIC;
                    remove.push_back(dropParent ? parent : index);
                    return std::nullopt;
                }
                if (!prefix)
                {
                    if (node.getStateSet())
                        node.setStateSet(nullptr);
                    if (parent != Render::NoParent && node.getNodeMask() == 1 && node.getNumParents() == 1)
                    {
                        remove.push_back(index);
                        return std::nullopt;
                    }
                }
                return index;
            });
            for (size_t i : remove)
                edges[edges[i].mParent].mNode->asGroup()->removeChild(edges[i].mNode);
        }
    }

    void stripSkin(osg::Node& root)
    {
        prune(root, std::nullopt);
    }

    void removeDrawables(osg::Node& root, std::string_view prefix)
    {
        prune(root, prefix);
    }

    JointBindings indexJoints(osg::Node& root, bool bonesOnly)
    {
        JointBindings out;
        scan(root, [&](osg::Node& node, size_t parent) -> std::optional<size_t> {
            auto* transform = dynamic_cast<osg::MatrixTransform*>(&node);
            if (!transform)
                return parent;
            out.mSources.push_back(transform);
            const auto bind = Misc::Convert::toGlm(osg::Matrixf(transform->getMatrix()));
            return out.mRig.add(
                { node.getName(), parent, bind }, !bonesOnly || dynamic_cast<osgAnimation::Bone*>(transform));
        });
        return out;
    }

    const osg::Group* findGroup(const osg::Node& root, std::string_view name)
    {
        const osg::Group* result = nullptr;
        scan(root, [&](const osg::Node& node, size_t parent) -> std::optional<size_t> {
            if (result)
                return std::nullopt;
            if (node.asGroup() && Misc::StringUtils::ciEqual(node.getName(), name))
            {
                result = node.asGroup();
                return std::nullopt;
            }
            return parent;
        });
        return result;
    }

    osg::Group* findGroup(osg::Node& root, std::string_view name)
    {
        return const_cast<osg::Group*>(findGroup(std::as_const(root), name));
    }

    std::vector<const osg::Node*> selectSkins(const osg::Node& root, std::string_view filter)
    {
        std::vector<Render::Part> parts;
        std::vector<const osg::Node*> sources;
        scan(root, [&](const osg::Node& node, size_t parent) -> std::optional<size_t> {
            parts.push_back({ node.getName(), parent,
                dynamic_cast<const RigGeometry*>(&node) || dynamic_cast<const RigGeometryHolder*>(&node) });
            sources.push_back(&node);
            return parts.size() - 1;
        });

        std::vector<const osg::Node*> result;
        for (const auto index : Render::selectParts(parts, filter, "tri "))
            if (std::find(result.begin(), result.end(), sources[index]) == result.end())
                result.push_back(sources[index]);
        return result;
    }

    void injectBones(osg::Node& root, const osg::Node& source, std::string_view marker)
    {
        std::vector<const osg::Group*> parents;
        scan(source, [&](const osg::Node& node, size_t parent) -> std::optional<size_t> {
            if (parent != Render::NoParent && hasUserDescription(&node, marker))
            {
                if (auto* target = findGroup(root, parents[parent]->getName()))
                    target->addChild(static_cast<osg::Node*>(node.clone(osg::CopyOp::DEEP_COPY_NODES)));
                return std::nullopt;
            }
            parents.push_back(node.asGroup());
            return parents.size() - 1;
        });
    }
}
