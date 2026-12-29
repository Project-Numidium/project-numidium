#include "scenenode.hpp"
#include "../bindingcontext.hpp"
#include "viewport.hpp"
#include <components/misc/vector.hpp>
#include <components/resource/scenemodel.hpp>
#include <components/sceneutil/actorbindings.hpp>

#include "../../mwbase/environment.hpp"
#include "../../mwbase/statemanager.hpp"

#include <cmath>
#include <components/luav2/datatypes/math.hpp>
#include <components/resource/scenemanager.hpp>
#include <components/vfs/manager.hpp>

namespace LuaV2
{
    using namespace LuaUtil::Binding;
    namespace
    {
        constexpr char type[] = "LuaV2.SceneNode";
        struct NodeHandle
        {
            std::shared_ptr<Viewport> mView;
            std::weak_ptr<SceneNode> mNode;
        };

        int indexNode(lua_State* lua);
        int assignNode(lua_State* lua);
        int equalNodes(lua_State* lua);
        int addGroup(lua_State* lua);
        int addModel(lua_State* lua);
        int addLocalPlayer(lua_State* lua);
        int getChildren(lua_State* lua);
        int findChild(lua_State* lua);
        int destroyNode(lua_State* lua);
    }

    void registerSceneNode(lua_State* lua)
    {
        if (luaL_newmetatable(lua, type))
        {
            setFunction<indexNode>(lua, "__index");
            setFunction<assignNode>(lua, "__newindex");
            setFunction<equalNodes>(lua, "__eq");
            lua_pushboolean(lua, false);
            lua_setfield(lua, -2, "__metatable");
            lua_setreadonly(lua, -1, true);
        }
        lua_pop(lua, 1);
    }

    void pushNode(lua_State* lua, const std::shared_ptr<Viewport>& viewport, SceneNode* node)
    {
        if (node)
            pushUserdata(lua, type, NodeHandle{ viewport, node->weak_from_this() });
        else
            lua_pushnil(lua);
    }

    namespace
    {
        void setPosition(SceneNode& node, const Math::Vector3& position)
        {
            if (glm::any(glm::greaterThan(glm::abs(position), Math::Vector3(1e7))))
                throw std::invalid_argument("Invalid scene coordinate");
            node.mTransform->setPosition(
                { static_cast<float>(position.x), static_cast<float>(position.y), static_cast<float>(position.z) });
        }

        void setRotation(SceneNode& node, const Math::Quaternion& rotation)
        {
            node.mTransform->setAttitude({ rotation.x, rotation.y, rotation.z, rotation.w });
        }
    }

    Misc::Vec3f readVector(lua_State* lua, int index)
    {
        const auto point = Math::readPoint(lua, index, 1e7);
        return { point.mX, point.mY, point.mZ };
    }

    void pushVector(lua_State* lua, const Misc::Vec3f& value)
    {
        Math::push(lua, Math::Vector3(value.x(), value.y(), value.z()));
    }

    namespace
    {
        using Kind = SceneNode::Kind;

        NodeHandle& getHandle(lua_State* lua, int index = 1)
        {
            auto& ref = handle<NodeHandle>(lua, index, type);
            if (ref.mView->mDestroyed || ref.mNode.expired())
                throw std::runtime_error("Scene node has been destroyed");
            return ref;
        }

        void moveTo(SceneNode& node, SceneNode& parent)
        {
            for (const auto* current = &parent; current; current = current->mParent)
                if (current == &node)
                    throw std::invalid_argument("Scene hierarchy cycle");
            if (node.mParent)
            {
                node.mParent->mTransform->removeChild(node.mTransform);
                std::erase(node.mParent->mChildren, &node);
            }
            node.mParent = &parent;
            parent.mChildren.push_back(&node);
            parent.mTransform->addChild(node.mTransform);
        }

        int addNode(lua_State* lua, Kind kind, std::string name, std::shared_ptr<Resource::SceneModel> model = {})
        {
            const auto& ref = getHandle(lua);
            auto& view = *ref.mView;
            if (view.mNodes.size() >= 512)
                throw std::runtime_error("Scene node limit reached");
            auto node = std::make_shared<SceneNode>();
            node->mName = std::move(name);
            node->mKind = kind;
            if (model)
            {
                node->mBindings = std::make_shared<SceneUtil::ActorBindings>(std::move(model));
                node->mTransform->setStaticModel(node->mBindings->presentation(), true);
            }
            view.mNodes.push_back(node);
            moveTo(*node, *ref.mNode.lock());
            if (kind == Kind::Player)
            {
                view.mPlayer = node.get();
                view.mScene.reset();
                view.mRefreshActor = true;
            }
            view.invalidate();
            pushNode(lua, ref.mView, node.get());
            return 1;
        }

        int addGroup(lua_State* lua)
        {
            return addNode(lua, Kind::Group, lua_isnoneornil(lua, 2) ? "Group" : std::string(checkString(lua, 2)));
        }

        int addModel(lua_State* lua)
        {
            const VFS::Path::Normalized path(checkString(lua, 2));
            auto resources = MWBase::Environment::get().getResourceSystem();
            if (!path.value().ends_with(".nif") || !resources->getVFS()->exists(path))
                throw std::invalid_argument("Expected an existing VFS .nif model");
            const auto model = resources->getSceneManager()->getInstance(path);
            return addNode(lua, Kind::Model, std::string(path.value()), model);
        }

        int addLocalPlayer(lua_State* lua)
        {
            if (getHandle(lua).mView->mPlayer)
                throw std::invalid_argument("This scene already contains the local player");
            if (MWBase::Environment::get().getStateManager()->getState() != MWBase::StateManager::State_Running)
                throw std::runtime_error("No active local player");
            return addNode(lua, Kind::Player, "LocalPlayer");
        }

        int getChildren(lua_State* lua)
        {
            const auto& ref = getHandle(lua);
            lua_newtable(lua);
            int i = 0;
            for (auto* child : ref.mNode.lock()->mChildren)
            {
                pushNode(lua, ref.mView, child);
                lua_rawseti(lua, -2, ++i);
            }
            return 1;
        }

        int findChild(lua_State* lua)
        {
            const auto& ref = getHandle(lua);
            const auto name = checkString(lua, 2);
            const auto& children = ref.mNode.lock()->mChildren;
            const auto it = std::ranges::find(children, name, &SceneNode::mName);
            pushNode(lua, ref.mView, it == children.end() ? nullptr : *it);
            return 1;
        }

        int destroyNode(lua_State* lua)
        {
            const auto& ref = getHandle(lua);
            auto& view = *ref.mView;
            auto node = ref.mNode.lock();
            if (!node->mParent)
                throw std::runtime_error("Destroy the viewport to remove its root");
            node->mParent->mTransform->removeChild(node->mTransform);
            std::erase(node->mParent->mChildren, node.get());
            std::vector<SceneNode*> removed{ node.get() };
            for (size_t i = 0; i < removed.size(); ++i)
            {
                if (removed[i] == view.mPlayer)
                {
                    view.mScene.reset();
                    view.mPlayer = nullptr;
                }
                const auto& children = removed[i]->mChildren;
                removed.insert(removed.end(), children.begin(), children.end());
            }
            std::erase_if(view.mNodes,
                [&](const auto& entry) { return std::ranges::find(removed, entry.get()) != removed.end(); });
            view.invalidate();
            return 0;
        }

        int equalNodes(lua_State* lua)
        {
            const auto& a = handle<NodeHandle>(lua, 1, type).mNode;
            const auto& b = handle<NodeHandle>(lua, 2, type).mNode;
            lua_pushboolean(lua, !a.owner_before(b) && !b.owner_before(a));
            return 1;
        }

        int indexNode(lua_State* lua)
        {
            const auto& ref = getHandle(lua);
            const auto& node = *ref.mNode.lock();
            const auto key = checkString(lua, 2);
            if (key == "Name")
                pushString(lua, node.mName);
            else if (key == "Parent")
                pushNode(lua, ref.mView, node.mParent);
            else if (key == "Kind")
                lua_pushstring(lua,
                    node.mKind == Kind::Player      ? "Player"
                        : node.mKind == Kind::Group ? "Group"
                                                    : "Model");
            else if (key == "Position" || key == "Rotation" || key == "Transform")
            {
                const auto& p = node.mTransform->getPosition();
                const auto& q = node.mTransform->getAttitude();
                const Math::Vector3 position(p.x(), p.y(), p.z());
                const Math::Quaternion rotation(q.w(), q.x(), q.y(), q.z());
                if (key == "Position")
                    Math::push(lua, position);
                else if (key == "Rotation")
                    Math::push(lua, rotation);
                else
                    Math::push(lua, Math::Transform{ position, rotation });
            }
            else if (key == "Scale")
                pushVector(lua, node.mTransform->getScale());
            else if (key == "Visible")
                lua_pushboolean(lua, node.mTransform->getNodeMask() != 0);
            else if (key == "AddGroup")
                pushFunction<addGroup>(lua);
            else if (key == "AddModel")
                pushFunction<addModel>(lua);
            else if (key == "AddLocalPlayer")
                pushFunction<addLocalPlayer>(lua);
            else if (key == "GetChildren")
                pushFunction<getChildren>(lua);
            else if (key == "FindFirstChildByName")
                pushFunction<findChild>(lua);
            else if (key == "Destroy")
                pushFunction<destroyNode>(lua);
            else
                throw std::invalid_argument("Unknown scene node property");
            return 1;
        }

        int assignNode(lua_State* lua)
        {
            const auto& ref = getHandle(lua);
            auto& node = *ref.mNode.lock();
            const auto key = checkString(lua, 2);
            if (key == "Name")
                node.mName = checkString(lua, 3);
            else if (key == "Parent")
            {
                const auto& parent = getHandle(lua, 3);
                if (!node.mParent || parent.mView != ref.mView)
                    throw std::invalid_argument("Expected a new parent in the same viewport for a non-root node");
                moveTo(node, *parent.mNode.lock());
            }
            else if (key == "Visible")
                node.mTransform->setNodeMask(checkBoolean(lua, 3) ? ~0u : 0);
            else if (key == "Position")
                setPosition(node, Math::read<Math::Vector3>(lua, 3));
            else if (key == "Rotation")
                setRotation(node, Math::read<Math::Quaternion>(lua, 3));
            else if (key == "Transform")
            {
                const auto& transform = Math::read<Math::Transform>(lua, 3);
                setPosition(node, transform.mPosition);
                setRotation(node, transform.mRotation);
            }
            else if (key == "Scale")
            {
                auto scale = readVector(lua, 3);
                if (scale.x() <= 0 || scale.y() <= 0 || scale.z() <= 0)
                    throw std::invalid_argument("Scale must be positive");
                node.mTransform->setScale(scale);
            }
            else
                throw std::invalid_argument("Unknown or read-only scene node property");
            ref.mView->invalidate();
            return 0;
        }
    }
}
