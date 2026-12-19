#include "math.hpp"

namespace LuaV2::Math
{
    namespace
    {
        constexpr char libraries[] = "Numidium.MathLibraries";
    }

    void initialize(lua_State* lua)
    {
        lua_newtable(lua);
        registerVectors(lua);
        registerQuaternion(lua);
        registerTransform(lua);
        registerRay(lua);
        lua_setreadonly(lua, -1, true);
        lua_setfield(lua, LUA_REGISTRYINDEX, libraries);
    }

    void registerTypes(lua_State* lua)
    {
        lua_getfield(lua, LUA_REGISTRYINDEX, libraries);
        for (const char* key : { name<Vector2>(), name<Vector3>(), name<Quaternion>(), name<Transform>(), name<Ray>() })
        {
            lua_getfield(lua, -1, key);
            lua_setfield(lua, -3, key);
        }
        lua_pop(lua, 1);
    }

    void pushVector3Library(lua_State* lua)
    {
        lua_getfield(lua, LUA_REGISTRYINDEX, libraries);
        lua_getfield(lua, -1, name<Vector3>());
        lua_remove(lua, -2);
    }

    double number(lua_State* lua, int index)
    {
        const double value = LuaUtil::Binding::checkNumber(lua, index);
        if (!std::isfinite(value))
            throw std::invalid_argument("Expected a finite number");
        return value;
    }

    Vector3 vector3(const Physics::Point& point)
    {
        return { point.mX, point.mY, point.mZ };
    }

    Physics::Point readPoint(lua_State* lua, int index, double limit)
    {
        const auto& value = read<Vector3>(lua, index);
        if (glm::any(glm::greaterThan(glm::abs(value), Vector3(limit))))
            throw std::invalid_argument("Invalid world coordinate");
        return { static_cast<float>(value.x), static_cast<float>(value.y), static_cast<float>(value.z) };
    }

    void validate(const Vector2& value)
    {
        if (!std::isfinite(value.x) || !std::isfinite(value.y))
            throw std::invalid_argument("Expected finite Vector2 components");
    }

    void validate(const Vector3& value)
    {
        if (!std::isfinite(value.x) || !std::isfinite(value.y) || !std::isfinite(value.z))
            throw std::invalid_argument("Expected finite Vector3 components");
    }

    void validate(const Quaternion& value)
    {
        if (!std::isfinite(glm::dot(value, value)))
            throw std::invalid_argument("Invalid quaternion");
    }

    void validate(const Transform& value)
    {
        validate(value.mPosition);
        validate(value.mRotation);
    }
}
