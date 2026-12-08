#ifndef COMPONENTS_LUA_SHAREDVALUES_H
#define COMPONENTS_LUA_SHAREDVALUES_H

#include <optional>
#include <variant>

#include <glm/gtc/quaternion.hpp>
#include <glm/mat4x4.hpp>
#include <glm/vec2.hpp>
#include <glm/vec3.hpp>
#include <glm/vec4.hpp>

#include <components/esm3/refnum.hpp>
#include <components/misc/color.hpp>

struct lua_State;

namespace ESM
{
    class RefId;
}

namespace LuaUtil
{
    class Box;
    using Vec2 = glm::vec2;
    using Vec3 = glm::vec3;
    using Vec4 = glm::vec4;

    // Matrix and quaternion representations share the same script-facing Transform interface.
    struct TransformM
    {
        glm::mat4 mM;
    };
    struct TransformQ
    {
        glm::quat mQ;
    };

    inline TransformM asTransform(const glm::mat4& m)
    {
        return { m };
    }
    inline TransformQ asTransform(const glm::quat& q)
    {
        return { q };
    }

    using SharedValue = std::variant<Vec2, Vec3, Vec4, TransformM, TransformQ, Misc::Color>;

    std::optional<SharedValue> readSharedValue(lua_State* lua, int index);
    void pushSharedValue(lua_State* lua, const SharedValue& value);

    ESM::RefNum readRefNumValue(lua_State* lua, int index);
    void pushRefNumValue(lua_State* lua, const ESM::RefNum& value);
    void pushRefId(lua_State* lua, const ESM::RefId& id);

    template <class T>
    std::optional<T> readMathValue(lua_State* lua, int index);
    template <class T>
    void pushMathValue(lua_State* lua, const T& value);
    template <class T>
    void pushMathMetatable(lua_State* lua);
}

#endif
