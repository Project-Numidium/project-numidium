#include "math.hpp"

namespace LuaV2::Math
{
    namespace QuaternionBinding
    {
        using namespace LuaUtil::Binding;

        int create(lua_State* lua);
        int fromEuler(lua_State* lua);
        int fromAxisAngle(lua_State* lua);
        int index(lua_State* lua);
        int multiply(lua_State* lua);
        int inverse(lua_State* lua);
        int rotateVector(lua_State* lua);
        int toEuler(lua_State* lua);
        int slerp(lua_State* lua);
        int toString(lua_State* lua);
    }

    void registerQuaternion(lua_State* lua)
    {
        using namespace QuaternionBinding;
        beginMetatable<Quaternion>(lua);
        setFunction<index>(lua, "__index");
        setFunction<multiply>(lua, "__mul");
        setFunction<toString>(lua, "__tostring");
        finishMetatable(lua);

        lua_newtable(lua);
        setFunction<create>(lua, "new");
        setFunction<fromEuler>(lua, "FromEulerAngles");
        setFunction<fromAxisAngle>(lua, "FromAxisAngle");
        push(lua, Quaternion(1, 0, 0, 0));
        lua_setfield(lua, -2, "Identity");
        publishLibrary<Quaternion>(lua);
    }

    Quaternion fromEulerAngles(const Vector3& angles)
    {
        // Match the ESM world rotation in Misc::Convert::makeOsgQuat. GLM composes right to left.
        return glm::conjugate(Quaternion(angles));
    }

    namespace QuaternionBinding
    {
        int create(lua_State* lua)
        {
            const Quaternion q(number(lua, 4), number(lua, 1), number(lua, 2), number(lua, 3));
            const double length = glm::length(q);
            if (length == 0 || !std::isfinite(length))
                throw std::invalid_argument("Expected a nonzero rotation quaternion");
            return push(lua, q / length);
        }

        int fromEuler(lua_State* lua)
        {
            return push(lua, fromEulerAngles({ number(lua, 1), number(lua, 2), number(lua, 3) }));
        }

        int fromAxisAngle(lua_State* lua)
        {
            const auto& axis = read<Vector3>(lua, 1);
            const double length = glm::length(axis);
            if (length == 0 || !std::isfinite(length))
                throw std::invalid_argument("Expected a nonzero rotation axis");
            return push(lua, glm::angleAxis(-number(lua, 2), axis / length));
        }

        int index(lua_State* lua)
        {
            const auto& q = read<Quaternion>(lua, 1);
            const auto key = checkString(lua, 2);
            if (key == "X")
                lua_pushnumber(lua, q.x);
            else if (key == "Y")
                lua_pushnumber(lua, q.y);
            else if (key == "Z")
                lua_pushnumber(lua, q.z);
            else if (key == "W")
                lua_pushnumber(lua, q.w);
            else if (key == "Inverse")
                pushFunction<inverse>(lua);
            else if (key == "RotateVector")
                pushFunction<rotateVector>(lua);
            else if (key == "ToEulerAngles")
                pushFunction<toEuler>(lua);
            else if (key == "Slerp")
                pushFunction<slerp>(lua);
            else
                lua_pushnil(lua);
            return 1;
        }

        int multiply(lua_State* lua)
        {
            const auto& q = read<Quaternion>(lua, 1);
            if (testUserdata(lua, 2, name<Vector3>()))
                return push(lua, q * read<Vector3>(lua, 2));
            return push(lua, glm::normalize(q * read<Quaternion>(lua, 2)));
        }

        int inverse(lua_State* lua)
        {
            return push(lua, glm::conjugate(read<Quaternion>(lua, 1)));
        }

        int rotateVector(lua_State* lua)
        {
            return push(lua, read<Quaternion>(lua, 1) * read<Vector3>(lua, 2));
        }

        int toEuler(lua_State* lua)
        {
            return push(lua, glm::eulerAngles(glm::conjugate(read<Quaternion>(lua, 1))));
        }

        int slerp(lua_State* lua)
        {
            const auto& a = read<Quaternion>(lua, 1);
            const auto& b = read<Quaternion>(lua, 2);
            return push(lua, glm::normalize(glm::slerp(a, b, number(lua, 3))));
        }

        int toString(lua_State* lua)
        {
            const auto& q = read<Quaternion>(lua, 1);
            pushString(lua, std::format("Quaternion({}, {}, {}, {})", q.x, q.y, q.z, q.w));
            return 1;
        }
    }
}
