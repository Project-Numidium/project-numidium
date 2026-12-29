#pragma once

#include <components/misc/vector.hpp>
#include <components/sceneutil/placement.hpp>
#include <memory>
namespace SceneUtil
{
    class ActorBindings;
}
#include <string>

struct lua_State;

namespace LuaV2
{
    struct Viewport;

    struct SceneNode : std::enable_shared_from_this<SceneNode>
    {
        enum class Kind
        {
            Group,
            Model,
            Player
        };
        Kind mKind = Kind::Group;
        std::string mName;
        SceneUtil::PlacementPtr mTransform = std::make_shared<SceneUtil::Placement>();
        std::shared_ptr<SceneUtil::ActorBindings> mBindings;
        SceneNode* mParent = nullptr;
        std::vector<SceneNode*> mChildren;
    };

    void registerSceneNode(lua_State* lua);
    void pushNode(lua_State* lua, const std::shared_ptr<Viewport>& viewport, SceneNode* node);
    Misc::Vec3f readVector(lua_State* lua, int index);
    void pushVector(lua_State* lua, const Misc::Vec3f& value);
}
