#pragma once

#include <components/lua/binding.hpp>
#include <components/physics/query.hpp>

#include <glm/gtc/quaternion.hpp>

namespace LuaV2::Math
{
    using Vector2 = glm::dvec2;
    using Vector3 = glm::dvec3;
    using Quaternion = glm::dquat;

    struct Ray
    {
        Vector3 mOrigin;
        Vector3 mDirection;
        double mLength;

        Vector3 destination() const { return mOrigin + mDirection * mLength; }
        bool operator==(const Ray&) const = default;
    };

    struct Transform
    {
        Vector3 mPosition;
        Quaternion mRotation;

        bool operator==(const Transform&) const = default;
    };

    void initialize(lua_State* lua);
    void registerTypes(lua_State* lua);
    void pushVector3Library(lua_State* lua);

    void registerRay(lua_State* lua);
    void registerVectors(lua_State* lua);
    void registerQuaternion(lua_State* lua);
    void registerTransform(lua_State* lua);

    double number(lua_State* lua, int index);
    Vector3 vector3(const Physics::Point& point);
    Physics::Point readPoint(lua_State* lua, int index, double limit = std::numeric_limits<float>::max());
    Quaternion fromEulerAngles(const Vector3& angles);

    void validate(const Vector2& value);
    void validate(const Vector3& value);
    void validate(const Quaternion& value);
    void validate(const Ray& value);
    void validate(const Transform& value);

    template <class T>
    constexpr const char* name();

    template <>
    constexpr const char* name<Vector2>()
    {
        return "Vector2";
    }
    template <>
    constexpr const char* name<Vector3>()
    {
        return "Vector3";
    }
    template <>
    constexpr const char* name<Quaternion>()
    {
        return "Quaternion";
    }
    template <>
    constexpr const char* name<Ray>()
    {
        return "Ray";
    }
    template <>
    constexpr const char* name<Transform>()
    {
        return "Transform";
    }

    template <class T>
    const T& read(lua_State* lua, int index)
    {
        auto* value = static_cast<const T*>(LuaUtil::Binding::testUserdata(lua, index, name<T>()));
        if (!value)
            throw std::invalid_argument(std::format("Expected {} at argument {}", name<T>(), index));
        return *value;
    }

    template <class T>
    int push(lua_State* lua, const T& value)
    {
        static_assert(std::is_trivially_destructible_v<T>);
        validate(value);
        std::construct_at(static_cast<T*>(lua_newuserdata(lua, sizeof(T))), value);
        luaL_getmetatable(lua, name<T>());
        lua_setmetatable(lua, -2);
        return 1;
    }

    template <class T>
    int equal(lua_State* lua)
    {
        lua_pushboolean(lua, read<T>(lua, 1) == read<T>(lua, 2));
        return 1;
    }

    template <class T>
    void beginMetatable(lua_State* lua)
    {
        luaL_newmetatable(lua, name<T>());
        lua_pushstring(lua, name<T>());
        lua_setfield(lua, -2, "__type");
        lua_pushboolean(lua, false);
        lua_setfield(lua, -2, "__metatable");
        LuaUtil::Binding::setFunction<equal<T>>(lua, "__eq");
    }

    inline void finishMetatable(lua_State* lua)
    {
        lua_setreadonly(lua, -1, true);
        lua_pop(lua, 1);
    }

    template <class T>
    void publishLibrary(lua_State* lua)
    {
        lua_setreadonly(lua, -1, true);
        lua_setfield(lua, -2, name<T>());
    }
}
