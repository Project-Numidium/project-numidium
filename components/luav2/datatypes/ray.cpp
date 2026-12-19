#include "math.hpp"

#include <cmath>

namespace LuaV2::Math
{
    namespace
    {
        int create(lua_State* lua);
        int index(lua_State* lua);
    }

    void registerRay(lua_State* lua)
    {
        beginMetatable<Ray>(lua);
        LuaUtil::Binding::setFunction<index>(lua, "__index");
        finishMetatable(lua);

        lua_newtable(lua);
        LuaUtil::Binding::setFunction<create>(lua, "new");
        publishLibrary<Ray>(lua);
    }

    void validate(const Ray& ray)
    {
        validate(ray.mOrigin);
        validate(ray.mDirection);
        if (!(ray.mLength > 0 && std::isfinite(ray.mLength)))
            throw std::invalid_argument("Expected a positive finite ray length");
        validate(ray.destination());
    }

    namespace
    {
        int create(lua_State* lua)
        {
            const auto& origin = read<Vector3>(lua, 1);
            const auto& direction = read<Vector3>(lua, 2);
            const double magnitude = std::hypot(direction.x, direction.y, direction.z);
            if (!(magnitude > 0 && std::isfinite(magnitude)))
                throw std::invalid_argument("Expected a non-zero finite ray direction");
            const double length = lua_isnoneornil(lua, 3) ? magnitude : number(lua, 3);
            return push(lua, Ray{ origin, direction / magnitude, length });
        }

        int index(lua_State* lua)
        {
            const auto& ray = read<Ray>(lua, 1);
            const auto key = LuaUtil::Binding::checkString(lua, 2);
            if (key == "Origin")
                return push(lua, ray.mOrigin);
            if (key == "Direction")
                return push(lua, ray.mDirection);
            if (key == "Destination")
                return push(lua, ray.destination());
            if (key == "Length")
                lua_pushnumber(lua, ray.mLength);
            else
                lua_pushnil(lua);
            return 1;
        }
    }
}
