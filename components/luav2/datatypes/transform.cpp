#include "math.hpp"

namespace LuaV2::Math
{
    namespace TransformBinding
    {
        using namespace LuaUtil::Binding;

        int create(lua_State* lua);
        int index(lua_State* lua);
        int multiply(lua_State* lua);
        int inverse(lua_State* lua);
        int toWorldSpace(lua_State* lua);
        int toObjectSpace(lua_State* lua);
        int pointToWorldSpace(lua_State* lua);
        int pointToObjectSpace(lua_State* lua);
        int vectorToWorldSpace(lua_State* lua);
        int vectorToObjectSpace(lua_State* lua);
        int lerp(lua_State* lua);
    }

    void registerTransform(lua_State* lua)
    {
        using namespace TransformBinding;
        beginMetatable<Transform>(lua);
        setFunction<index>(lua, "__index");
        setFunction<multiply>(lua, "__mul");
        finishMetatable(lua);

        lua_newtable(lua);
        setFunction<create>(lua, "new");
        push(lua, Transform{ Vector3(0), Quaternion(1, 0, 0, 0) });
        lua_setfield(lua, -2, "Identity");
        publishLibrary<Transform>(lua);
    }

    namespace TransformBinding
    {
        int create(lua_State* lua)
        {
            const auto& position = read<Vector3>(lua, 1);
            const auto rotation = lua_isnoneornil(lua, 2) ? Quaternion(1, 0, 0, 0) : read<Quaternion>(lua, 2);
            return push(lua, Transform{ position, rotation });
        }

        int index(lua_State* lua)
        {
            const auto& t = read<Transform>(lua, 1);
            const auto key = checkString(lua, 2);
            if (key == "Position")
                return push(lua, t.mPosition);
            if (key == "Rotation")
                return push(lua, t.mRotation);
            if (key == "RightVector")
                return push(lua, t.mRotation * Vector3(1, 0, 0));
            if (key == "ForwardVector")
                return push(lua, t.mRotation * Vector3(0, 1, 0));
            if (key == "UpVector")
                return push(lua, t.mRotation * Vector3(0, 0, 1));
            if (key == "Inverse")
                pushFunction<inverse>(lua);
            else if (key == "ToWorldSpace")
                pushFunction<toWorldSpace>(lua);
            else if (key == "ToObjectSpace")
                pushFunction<toObjectSpace>(lua);
            else if (key == "PointToWorldSpace")
                pushFunction<pointToWorldSpace>(lua);
            else if (key == "PointToObjectSpace")
                pushFunction<pointToObjectSpace>(lua);
            else if (key == "VectorToWorldSpace")
                pushFunction<vectorToWorldSpace>(lua);
            else if (key == "VectorToObjectSpace")
                pushFunction<vectorToObjectSpace>(lua);
            else if (key == "Lerp")
                pushFunction<lerp>(lua);
            else
                lua_pushnil(lua);
            return 1;
        }

        int multiply(lua_State* lua)
        {
            return testUserdata(lua, 2, name<Vector3>()) ? pointToWorldSpace(lua) : toWorldSpace(lua);
        }

        int inverse(lua_State* lua)
        {
            const auto& t = read<Transform>(lua, 1);
            const auto rotation = glm::conjugate(t.mRotation);
            return push(lua, Transform{ rotation * -t.mPosition, rotation });
        }

        int toWorldSpace(lua_State* lua)
        {
            const auto& parent = read<Transform>(lua, 1);
            const auto& child = read<Transform>(lua, 2);
            return push(lua,
                Transform{ parent.mPosition + parent.mRotation * child.mPosition,
                    glm::normalize(parent.mRotation * child.mRotation) });
        }

        int toObjectSpace(lua_State* lua)
        {
            const auto& parent = read<Transform>(lua, 1);
            const auto& world = read<Transform>(lua, 2);
            const auto rotation = glm::conjugate(parent.mRotation);
            return push(lua,
                Transform{
                    rotation * (world.mPosition - parent.mPosition), glm::normalize(rotation * world.mRotation) });
        }

        int pointToWorldSpace(lua_State* lua)
        {
            const auto& t = read<Transform>(lua, 1);
            return push(lua, t.mPosition + t.mRotation * read<Vector3>(lua, 2));
        }

        int pointToObjectSpace(lua_State* lua)
        {
            const auto& t = read<Transform>(lua, 1);
            return push(lua, glm::conjugate(t.mRotation) * (read<Vector3>(lua, 2) - t.mPosition));
        }

        int vectorToWorldSpace(lua_State* lua)
        {
            return push(lua, read<Transform>(lua, 1).mRotation * read<Vector3>(lua, 2));
        }

        int vectorToObjectSpace(lua_State* lua)
        {
            return push(lua, glm::conjugate(read<Transform>(lua, 1).mRotation) * read<Vector3>(lua, 2));
        }

        int lerp(lua_State* lua)
        {
            const auto& a = read<Transform>(lua, 1);
            const auto& b = read<Transform>(lua, 2);
            const double alpha = number(lua, 3);
            return push(lua,
                Transform{ glm::mix(a.mPosition, b.mPosition, alpha),
                    glm::normalize(glm::slerp(a.mRotation, b.mRotation, alpha)) });
        }
    }
}
