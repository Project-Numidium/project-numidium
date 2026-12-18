#include "math.hpp"

namespace LuaV2::Math
{
    namespace
    {
        using namespace LuaUtil::Binding;

        template <class V>
        struct VectorBinding
        {
            static void registerType(lua_State* lua)
            {
                beginMetatable<V>(lua);
                setFunction<index>(lua, "__index");
                setFunction<add>(lua, "__add");
                setFunction<subtract>(lua, "__sub");
                setFunction<negate>(lua, "__unm");
                setFunction<multiply>(lua, "__mul");
                setFunction<divide>(lua, "__div");
                setFunction<toString>(lua, "__tostring");
                finishMetatable(lua);

                lua_newtable(lua);
                setFunction<create>(lua, "new");
                push(lua, V(0));
                lua_setfield(lua, -2, "Zero");
                push(lua, V(1));
                lua_setfield(lua, -2, "One");
                publishLibrary<V>(lua);
            }

            static int create(lua_State* lua)
            {
                if constexpr (V::length() == 2)
                    return push(lua, Vector2(number(lua, 1), number(lua, 2)));
                else
                    return push(lua, Vector3(number(lua, 1), number(lua, 2), number(lua, 3)));
            }

            static double magnitude(const V& v)
            {
                if constexpr (V::length() == 2)
                    return std::hypot(v.x, v.y);
                else
                    return std::hypot(v.x, v.y, v.z);
            }

            static int index(lua_State* lua)
            {
                const auto& v = read<V>(lua, 1);
                const auto key = checkString(lua, 2);
                if (key == "X")
                    lua_pushnumber(lua, v.x);
                else if (key == "Y")
                    lua_pushnumber(lua, v.y);
                else if (key == "Z" && V::length() == 3)
                    lua_pushnumber(lua, v[2]);
                else if (key == "Magnitude")
                    lua_pushnumber(lua, magnitude(v));
                else if (key == "Unit")
                {
                    const double length = magnitude(v);
                    return push(lua, length == 0 ? V(0) : v / length);
                }
                else if (key == "Dot")
                    pushFunction<dot>(lua);
                else if (key == "Cross")
                    pushFunction<cross>(lua);
                else if (key == "Lerp")
                    pushFunction<lerp>(lua);
                else
                    lua_pushnil(lua);
                return 1;
            }

            static int add(lua_State* lua) { return push(lua, read<V>(lua, 1) + read<V>(lua, 2)); }

            static int subtract(lua_State* lua) { return push(lua, read<V>(lua, 1) - read<V>(lua, 2)); }

            static int negate(lua_State* lua) { return push(lua, -read<V>(lua, 1)); }

            static int multiply(lua_State* lua)
            {
                if (lua_type(lua, 1) == LUA_TNUMBER)
                    return push(lua, number(lua, 1) * read<V>(lua, 2));
                if (lua_type(lua, 2) == LUA_TNUMBER)
                    return push(lua, read<V>(lua, 1) * number(lua, 2));
                return push(lua, read<V>(lua, 1) * read<V>(lua, 2));
            }

            static int divide(lua_State* lua)
            {
                const V divisor = lua_type(lua, 2) == LUA_TNUMBER ? V(number(lua, 2)) : read<V>(lua, 2);
                if (glm::any(glm::equal(divisor, V(0))))
                    throw std::invalid_argument("Cannot divide by zero");
                return push(lua, read<V>(lua, 1) / divisor);
            }

            static int dot(lua_State* lua)
            {
                lua_pushnumber(lua, glm::dot(read<V>(lua, 1), read<V>(lua, 2)));
                return 1;
            }

            static int cross(lua_State* lua)
            {
                const auto& a = read<V>(lua, 1);
                const auto& b = read<V>(lua, 2);
                if constexpr (V::length() == 2)
                {
                    lua_pushnumber(lua, a.x * b.y - a.y * b.x);
                    return 1;
                }
                else
                    return push(lua, glm::cross(a, b));
            }

            static int lerp(lua_State* lua)
            {
                return push(lua, glm::mix(read<V>(lua, 1), read<V>(lua, 2), number(lua, 3)));
            }

            static int toString(lua_State* lua)
            {
                const auto& v = read<V>(lua, 1);
                if constexpr (V::length() == 2)
                    pushString(lua, std::format("Vector2({}, {})", v.x, v.y));
                else
                    pushString(lua, std::format("Vector3({}, {}, {})", v.x, v.y, v.z));
                return 1;
            }
        };
    }

    void registerVectors(lua_State* lua)
    {
        VectorBinding<Vector2>::registerType(lua);
        VectorBinding<Vector3>::registerType(lua);
    }
}
