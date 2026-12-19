#pragma once

#include <memory>
#include <osg/PositionAttitudeTransform>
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
        osg::ref_ptr<osg::PositionAttitudeTransform> mTransform = new osg::PositionAttitudeTransform;
        SceneNode* mParent = nullptr;
        std::vector<SceneNode*> mChildren;
    };

    void registerSceneNode(lua_State* lua);
    void pushNode(lua_State* lua, const std::shared_ptr<Viewport>& viewport, SceneNode* node);
    osg::Vec3f readVector(lua_State* lua, int index);
    void pushVector(lua_State* lua, const osg::Vec3f& value);
}
