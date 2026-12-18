#include "physicsservice.hpp"
#include "datatypes/math.hpp"

#include "runtime.hpp"

#include <components/lua/binding.hpp>

#include <cmath>

namespace LuaV2
{
    using namespace LuaUtil::Binding;
    namespace
    {
        int raycast(lua_State* lua);
        int spherecast(lua_State* lua);
        int capsulecast(lua_State* lua);
        int overlapsCapsule(lua_State* lua);

        void addQueries(lua_State* lua, Physics::Cast& cast)
        {
            lua_pushlightuserdata(lua, &cast);
            setFunction<raycast>(lua, "Raycast", 1);
            lua_pushlightuserdata(lua, &cast);
            setFunction<spherecast>(lua, "Spherecast", 1);
            lua_pushlightuserdata(lua, &cast);
            setFunction<capsulecast>(lua, "Capsulecast", 1);
            lua_pushlightuserdata(lua, &cast);
            setFunction<overlapsCapsule>(lua, "OverlapsCapsule", 1);
        }
    }

    void registerPhysicsService(Runtime& runtime, Role role, World& world)
    {
        if (world.mCast)
            runtime.registerService(role, "PhysicsService", [&](lua_State* lua) { addQueries(lua, world.mCast); });
    }

    void pushPhysicsService(lua_State* lua, Physics::Cast& cast)
    {
        if (!cast)
        {
            lua_pushnil(lua);
            return;
        }
        lua_newtable(lua);
        addQueries(lua, cast);
        lua_setreadonly(lua, -1, true);
    }

    namespace
    {
        int query(lua_State* lua, float radius, float height)
        {
            auto& cast = *static_cast<Physics::Cast*>(lua_touserdata(lua, lua_upvalueindex(1)));
            const auto hit = cast({ Math::readPoint(lua, 2), Math::readPoint(lua, 3), radius, height });
            if (!hit)
            {
                lua_pushnil(lua);
                return 1;
            }
            lua_createtable(lua, 0, 3);
            Math::push(lua, Math::vector3(hit->mPosition));
            lua_setfield(lua, -2, "Position");
            Math::push(lua, Math::vector3(hit->mNormal));
            lua_setfield(lua, -2, "Normal");
            lua_pushnumber(lua, hit->mFraction);
            lua_setfield(lua, -2, "Fraction");
            lua_setreadonly(lua, -1, true);
            return 1;
        }

        int raycast(lua_State* lua)
        {
            return query(lua, 0, 0);
        }

        float readRadius(lua_State* lua, int index = 4)
        {
            const auto radius = static_cast<float>(checkNumber(lua, index));
            if (!(radius > 0))
                throw std::invalid_argument("Expected a positive radius");
            return radius;
        }

        int spherecast(lua_State* lua)
        {
            return query(lua, readRadius(lua), 0);
        }

        int overlapsCapsule(lua_State* lua)
        {
            auto& cast = *static_cast<Physics::Cast*>(lua_touserdata(lua, lua_upvalueindex(1)));
            const auto center = Math::readPoint(lua, 2);
            const auto radius = readRadius(lua, 3);
            const auto height = static_cast<float>(checkNumber(lua, 4));
            lua_pushboolean(lua, cast({ center, center, radius, height, true }).has_value());
            return 1;
        }

        int capsulecast(lua_State* lua)
        {
            const float radius = readRadius(lua);
            const auto height = static_cast<float>(checkNumber(lua, 5));
            if (!(height >= 2 * radius))
                throw std::invalid_argument("Capsule height must include both ends");
            return query(lua, radius, height);
        }
    }
}
