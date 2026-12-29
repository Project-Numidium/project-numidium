#include "actorbindings.hpp"

#include "riggeometry.hpp"
#include "riggeometryosgaextension.hpp"
#include "util.hpp"

#include <components/misc/convert.hpp>

#include <osg/Camera>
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
        void scan(Node& root, Visit&& visit)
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
                if (!node.getNodeMask() || path.contains(&node))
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

    glm::dmat4 actorTransform(const osg::Node& node, const osg::Node* root)
    {
        glm::dmat4 result(1.);
        // A single-parent chain is usual. Detect malformed cycles without allocating a path per query.
        const osg::Node* slow = &node;
        bool advance = false;
        for (auto* current = &node; current; current = current->getNumParents() ? current->getParent(0) : nullptr)
        {
            if (const auto* transform = current->asTransform())
            {
                const bool absolute = transform->getReferenceFrame() != osg::Transform::RELATIVE_RF;
                if (dynamic_cast<const osg::Camera*>(current) && (absolute || !current->getNumParents()))
                    break;
                osg::Matrixd local;
                transform->computeLocalToWorldMatrix(local, nullptr);
                result = Misc::Convert::toGlmDouble(local) * result;
                if (absolute)
                    break;
            }
            if (current == root || !current->getNumParents())
                break;
            if (advance)
                slow = slow->getParent(0);
            advance = !advance;
            if (current->getParent(0) == slow)
                throw std::runtime_error("Cycle in actor attachment path");
        }
        return result;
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
