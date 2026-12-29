#include "actorbindings.hpp"

#include "controller.hpp"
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
        // Native factories emit a parent-first tree. A record id of zero is synthetic.
        const auto& nodes = mModel->mScene.mNodes;
        std::vector<Index> parents(nodes.size());
        mOrder.reserve(nodes.size());
        for (size_t i = 0; i < nodes.size(); ++i)
        {
            const auto& node = nodes[i];
            const auto id = mScene.add(parents[i], node.mLocal.value_or(glm::dmat4(1.)), node.mAbsolute);
            mOrder.push_back(id);
            if (node.mId)
                mScene.bindRecord(static_cast<unsigned>(node.mId - 1), id);
            for (const auto& edge : node.mChildren)
            {
                if (edge.mIndex <= i || parents.at(edge.mIndex))
                    throw std::invalid_argument("Invalid native model parent");
                parents[edge.mIndex] = id;
            }
        }
        ++mRevision;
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
                mSources[it->second.mSlot]->asGroup()->removeChild(mSources[id.mSlot]);
                mMounts.erase(it);
            }
        }
        for (auto id : removed)
        {
            auto& source = mSources[id.mSlot];
            if (auto it = mGroups.find(source->getName()); it != mGroups.end())
            {
                std::erase(it->second, id);
                if (it->second.empty())
                    mGroups.erase(it);
            }
            if (index(*source) == id)
                mIndices.erase(source.get());
            source = nullptr;
        }
        std::erase_if(mOrder, [&](Index id) { return !mScene.contains(id); });
        ++mRevision;
    }

    void ActorBindings::visitControllers(Index root, ControllerVisitor& visitor) const
    {
        if (mModel || !mScene.contains(root))
            return;
        std::vector<Index> pending{ root };
        while (!pending.empty())
        {
            const auto id = pending.back();
            pending.pop_back();
            visitor.visitControllers(*node(id));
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
        return !mModel && mScene.contains(id) ? mSources[id.mSlot].get() : nullptr;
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
        const auto it = mGroups.find(name);
        if (it != mGroups.end())
            for (auto id : it->second)
                if ((!root || owns(root, id)) && node(id)->getNodeMask())
                    return node(id)->asGroup();
        return nullptr;
    }

    JointBindings ActorBindings::joints(bool bonesOnly) const
    {
        JointBindings result;
        if (mModel)
        {
            for (const auto id : mOrder)
            {
                const auto parent = mScene.parent(id);
                result.mRig.add({ mModel->mNames.at(id.mSlot), parent.mSlot, glm::mat4(mScene.local(id)) });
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
        if (mModel)
        {
            mModel->mScene.mNodes[id.mSlot].mLocal = matrix;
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
