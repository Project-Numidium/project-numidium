#include "mathbindings.hpp"

#include "binding.hpp"
#include "readonly.hpp"
#include "shapes/box.hpp"
#include "sharedvalues.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <iomanip>
#include <limits>
#include <sstream>
#include <tuple>

#include <MyGUI_StringUtility.h>
#include <components/misc/convert.hpp>
#include <components/misc/mathutil.hpp>
#include <components/misc/strings/algorithm.hpp>

#include <glm/gtc/matrix_transform.hpp>
#define GLM_ENABLE_EXPERIMENTAL
#include <glm/gtx/matrix_decompose.hpp>

namespace LuaUtil
{
    namespace
    {
        template <class T>
        T argument(lua_State* lua, int index)
        {
            if constexpr (std::is_same_v<T, float>)
                return static_cast<float>(Binding::checkNumber(lua, index));
            else if constexpr (std::is_same_v<T, std::string_view>)
                return Binding::checkString(lua, index);
            else if (auto value = readMathValue<T>(lua, index))
                return *value;
            else
                throw std::runtime_error(std::format("bad argument #{} (value is not a valid userdata)", index));
        }

        template <class T>
        int result(lua_State* lua, const T& value)
        {
            if constexpr (std::is_same_v<T, bool>)
                lua_pushboolean(lua, value);
            else if constexpr (std::is_arithmetic_v<T>)
                lua_pushnumber(lua, value);
            else if constexpr (std::is_convertible_v<T, std::string_view>)
                Binding::pushString(lua, value);
            else
                pushMathValue(lua, value);
            return 1;
        }

        template <class... T>
        int result(lua_State* lua, const std::tuple<T...>& values)
        {
            std::apply([lua](const auto&... value) { (static_cast<void>(result(lua, value)), ...); }, values);
            return sizeof...(T);
        }

        template <auto Function>
        int mathCall(lua_State* lua)
        {
            return [lua]<class R, class... T>(R (*fn)(T...)) {
                return [&]<std::size_t... I>(std::index_sequence<I...>) {
                    return result(lua, fn(argument<std::remove_cvref_t<T>>(lua, static_cast<int>(I) + 1)...));
                }(std::index_sequence_for<T...>{});
            }(Function);
        }

        template <auto Function>
        void bind(lua_State* lua, const char* name)
        {
            Binding::setFunction<mathCall<Function>>(lua, name);
        }

        int lookupMethod(lua_State* lua)
        {
            lua_pushvalue(lua, 2);
            lua_rawget(lua, lua_upvalueindex(1));
            return 1;
        }

        template <class V>
        int vectorIndex(lua_State* lua)
        {
            if (lua_type(lua, 2) != LUA_TSTRING)
                return lookupMethod(lua);
            const auto key = Binding::checkString(lua, 2);
            if (key.empty() || key.size() > 4)
                return lookupMethod(lua);

            constexpr std::string_view components = "xyzw";
            const auto v = argument<V>(lua, 1);
            std::array<float, 4> values{};
            for (std::size_t i = 0; i < key.size(); ++i)
            {
                if (key[i] == '0' || key[i] == '1')
                    values[i] = static_cast<float>(key[i] - '0');
                else if (const auto component = components.find(key[i]); component < V::length())
                    values[i] = v[static_cast<int>(component)];
                else
                    return lookupMethod(lua);
            }
            switch (key.size())
            {
                case 1:
                    return result(lua, values[0]);
                case 2:
                    return result(lua, Vec2(values[0], values[1]));
                case 3:
                    return result(lua, Vec3(values[0], values[1], values[2]));
                default:
                    return result(lua, Vec4(values[0], values[1], values[2], values[3]));
            }
        }

        template <class V>
        int vectorMultiply(lua_State* lua)
        {
            const auto a = argument<V>(lua, 1);
            if (lua_type(lua, 2) == LUA_TNUMBER)
                return result(lua, a * argument<float>(lua, 2));
            return result(lua, glm::dot(a, argument<V>(lua, 2)));
        }

        template <class V>
        void registerVector(lua_State* lua)
        {
            pushMathMetatable<V>(lua);
            bind<+[](V v) { return -v; }>(lua, "__unm");
            bind<+[](V a, V b) { return a + b; }>(lua, "__add");
            bind<+[](V a, V b) { return a - b; }>(lua, "__sub");
            bind<+[](V a, V b) { return a == b; }>(lua, "__eq");
            Binding::setFunction<vectorMultiply<V>>(lua, "__mul");
            bind<+[](V a, float b) { return a / b; }>(lua, "__div");
            bind<+[](V v) {
                std::ostringstream out;
                out << std::setprecision(std::numeric_limits<float>::max_exponent10) << '(' << v[0];
                for (int i = 1; i < V::length(); ++i)
                    out << ", " << v[i];
                out << ')';
                return out.str();
            }>(lua, "__tostring");
            if constexpr (std::is_same_v<V, Vec3>)
                bind<+[](Vec3 a, Vec3 b) { return glm::cross(a, b); }>(lua, "__pow");

            lua_newtable(lua);
            bind<+[](V a, V b) { return glm::dot(a, b); }>(lua, "dot");
            bind<+[](V v) { return glm::length(v); }>(lua, "length");
            bind<+[](V v) { return glm::dot(v, v); }>(lua, "length2");
            bind<+[](V v) {
                const float length = glm::length(v);
                return std::tuple(length == 0.f ? V(0.f) : v * (1.f / length), length);
            }>(lua, "normalize");
            bind<+[](V a, V b) { return a * b; }>(lua, "emul");
            bind<+[](V a, V b) { return a / b; }>(lua, "ediv");
            if constexpr (std::is_same_v<V, Vec2>)
                bind<+[](Vec2 v, float a) {
                    return Misc::Convert::toGlm(Misc::rotateVec2f(Misc::Convert::fromGlm(v), a));
                }>(lua, "rotate");
            if constexpr (std::is_same_v<V, Vec3>)
                bind<+[](Vec3 a, Vec3 b) { return glm::cross(a, b); }>(lua, "cross");
            Binding::setFunction<vectorIndex<V>>(lua, "__index", 1);
            lua_pop(lua, 1);
        }

        int makeBox(lua_State* lua)
        {
            if (auto transform = readMathValue<TransformM>(lua, 1))
                return result(lua, Box(transform->mM));
            if (auto transform = readMathValue<TransformQ>(lua, 1))
                return result(lua, Box(Vec3(), Vec3(1.f), transform->mQ));
            return result(lua, Box(argument<Vec3>(lua, 1), argument<Vec3>(lua, 2)));
        }

        int boxIndex(lua_State* lua)
        {
            if (lua_type(lua, 2) == LUA_TSTRING)
            {
                const auto key = Binding::checkString(lua, 2);
                const auto box = argument<Box>(lua, 1);
                if (key == "center")
                    return result(lua, box.mCenter);
                if (key == "halfSize")
                    return result(lua, box.mHalfSize);
                if (key == "transform")
                    return result(lua, asTransform(box.asTransform()));
                if (key == "vertices")
                {
                    const auto vertices = box.vertices();
                    lua_createtable(lua, static_cast<int>(vertices.size()), 0);
                    for (std::size_t i = 0; i < vertices.size(); ++i)
                    {
                        pushMathValue(lua, vertices[i]);
                        lua_rawseti(lua, -2, static_cast<int>(i) + 1);
                    }
                    return 1;
                }
            }
            lua_pushnil(lua);
            return 1;
        }

        int colorIndex(lua_State* lua)
        {
            if (lua_type(lua, 2) == LUA_TSTRING)
            {
                const auto key = Binding::checkString(lua, 2);
                const auto color = argument<Misc::Color>(lua, 1);
                if (key == "r")
                    return result(lua, color.r());
                if (key == "g")
                    return result(lua, color.g());
                if (key == "b")
                    return result(lua, color.b());
                if (key == "a")
                    return result(lua, color.a());
            }
            return lookupMethod(lua);
        }

        Misc::Color commaColor(std::string_view value)
        {
            const auto invalid
                = [&] { return std::runtime_error("Invalid comma-separated color: " + std::string(value)); };
            if (std::any_of(value.begin(), value.end(),
                    [](unsigned char c) { return !std::isdigit(c) && c != ' ' && c != ','; }))
                throw invalid();
            std::vector<std::string> rgba;
            Misc::StringUtils::split(value, rgba, ",");
            if (rgba.size() == 3)
                rgba.push_back("255");
            if (rgba.size() != 4)
                throw invalid();
            return { MyGUI::utility::parseInt(rgba[0]) / 255.f, MyGUI::utility::parseInt(rgba[1]) / 255.f,
                MyGUI::utility::parseInt(rgba[2]) / 255.f, MyGUI::utility::parseInt(rgba[3]) / 255.f };
        }

        template <class T>
        auto anglesXZ(T transform)
        {
            if constexpr (std::is_same_v<T, TransformM>)
                return Misc::toEulerAnglesXZ(transform.mM);
            else
                return Misc::toEulerAnglesXZ(transform.mQ);
        }

        template <class T>
        auto anglesZYX(T transform)
        {
            if constexpr (std::is_same_v<T, TransformM>)
                return Misc::toEulerAnglesZYX(transform.mM);
            else
                return Misc::toEulerAnglesZYX(transform.mQ);
        }

        template <class T>
        Vec3 apply(T transform, Vec3 v)
        {
            if constexpr (std::is_same_v<T, TransformM>)
                return Vec3(transform.mM * Vec4(v, 1.f));
            else
                return transform.mQ * v;
        }

        template <class T>
        int transformMultiply(lua_State* lua)
        {
            const auto a = argument<T>(lua, 1);
            if (auto b = readMathValue<Vec3>(lua, 2))
                return result(lua, apply(a, *b));
            if constexpr (std::is_same_v<T, TransformQ>)
                if (auto b = readMathValue<TransformQ>(lua, 2))
                    return result(lua, asTransform(a.mQ * b->mQ));
            const auto matrix = [](const auto& t) {
                if constexpr (std::is_same_v<std::decay_t<decltype(t)>, TransformM>)
                    return t.mM;
                else
                    return glm::mat4_cast(t.mQ);
            };
            if (auto b = readMathValue<TransformM>(lua, 2))
                return result(lua, asTransform(matrix(a) * b->mM));
            return result(lua, asTransform(matrix(a) * glm::mat4_cast(argument<TransformQ>(lua, 2).mQ)));
        }

        std::string transformString(TransformM value)
        {
            Vec3 scale{}, translation{}, skew{};
            Vec4 perspective{};
            glm::quat rotation{};
            glm::decompose(value.mM, scale, rotation, translation, skew, perspective);
            const float angle = glm::angle(rotation);
            const Vec3 axis = glm::axis(rotation);
            std::ostringstream out;
            out << "TransformM{ ";
            if (glm::dot(translation, translation) > 0)
                out << "move(" << translation.x << ", " << translation.y << ", " << translation.z << ") ";
            if (angle != 0)
                out << "rotation(angle=" << angle << ", axis=(" << axis.x << ", " << axis.y << ", " << axis.z << ")) ";
            if (scale != Vec3(1.f))
                out << "scale(" << scale.x << ", " << scale.y << ", " << scale.z << ") ";
            out << '}';
            return out.str();
        }

        template <class T>
        void registerTransform(lua_State* lua)
        {
            pushMathMetatable<T>(lua);
            Binding::setFunction<transformMultiply<T>>(lua, "__mul");
            if constexpr (std::is_same_v<T, TransformM>)
                bind<transformString>(lua, "__tostring");
            else
                bind<+[](TransformQ q) {
                    const Vec3 axis = glm::axis(q.mQ);
                    std::ostringstream out;
                    out << "TransformQ{ rotation(angle=" << glm::angle(q.mQ) << ", axis=(" << axis.x << ", " << axis.y
                        << ", " << axis.z << ")) }";
                    return out.str();
                }>(lua, "__tostring");

            lua_newtable(lua);
            bind<apply<T>>(lua, "apply");
            bind<+[](T t) {
                if constexpr (std::is_same_v<T, TransformM>)
                {
                    if (std::abs(glm::determinant(t.mM)) <= std::numeric_limits<float>::epsilon())
                        throw std::runtime_error("This Transform is not invertible");
                    return asTransform(glm::inverse(t.mM));
                }
                else
                    return asTransform(glm::inverse(t.mQ));
            }>(lua, "inverse");
            bind<+[](T t) { return anglesXZ(t).z(); }>(lua, "getYaw");
            bind<+[](T t) { return anglesXZ(t).x(); }>(lua, "getPitch");
            bind<+[](T t) {
                const auto a = anglesXZ(t);
                return std::tuple(a.x(), a.z());
            }>(lua, "getAnglesXZ");
            bind<+[](T t) {
                const auto a = anglesZYX(t);
                return std::tuple(a.z(), a.y(), a.x());
            }>(lua, "getAnglesZYX");
            lua_setfield(lua, -2, "__index");
            lua_pop(lua, 1);
        }

        template <bool Scale>
        int matrixTransform(lua_State* lua)
        {
            const Vec3 v = lua_type(lua, 1) == LUA_TNUMBER
                ? Vec3(argument<float>(lua, 1), argument<float>(lua, 2), argument<float>(lua, 3))
                : argument<Vec3>(lua, 1);
            if constexpr (Scale)
                return result(lua, asTransform(glm::scale(glm::mat4(1.f), v)));
            else
                return result(lua, asTransform(glm::translate(glm::mat4(1.f), v)));
        }
    }

    void pushMathPackage(lua_State* lua)
    {
        registerVector<Vec2>(lua);
        registerVector<Vec3>(lua);
        registerVector<Vec4>(lua);
        registerTransform<TransformM>(lua);
        registerTransform<TransformQ>(lua);

        pushMathMetatable<Box>(lua);
        Binding::setFunction<boxIndex>(lua, "__index");
        bind<+[](Box a, Box b) { return a == b; }>(lua, "__eq");
        bind<+[](Box b) {
            std::ostringstream out;
            out << "Box{ center(" << b.mCenter.x << ", " << b.mCenter.y << ", " << b.mCenter.z << ") halfSize("
                << b.mHalfSize.x << ", " << b.mHalfSize.y << ", " << b.mHalfSize.z << ")  }";
            return out.str();
        }>(lua, "__tostring");
        lua_pop(lua, 1);

        pushMathMetatable<Misc::Color>(lua);
        bind<+[](Misc::Color c) { return c.toString(); }>(lua, "__tostring");
        bind<+[](Misc::Color a, Misc::Color b) { return a == b; }>(lua, "__eq");
        lua_newtable(lua);
        bind<+[](Misc::Color c) { return Vec4(c.r(), c.g(), c.b(), c.a()); }>(lua, "asRgba");
        bind<+[](Misc::Color c) { return Vec3(c.r(), c.g(), c.b()); }>(lua, "asRgb");
        bind<+[](Misc::Color c) { return c.toHex(); }>(lua, "asHex");
        Binding::setFunction<colorIndex>(lua, "__index", 1);
        lua_pop(lua, 1);

        lua_newtable(lua);
        bind<+[](float x, float y) { return Vec2(x, y); }>(lua, "vector2");
        bind<+[](float x, float y, float z) { return Vec3(x, y, z); }>(lua, "vector3");
        bind<+[](float x, float y, float z, float w) { return Vec4(x, y, z, w); }>(lua, "vector4");
        Binding::setFunction<makeBox>(lua, "box");

        lua_newtable(lua);
        bind<+[](float r, float g, float b, float a) { return Misc::Color(r, g, b, a); }>(lua, "rgba");
        bind<+[](float r, float g, float b) { return Misc::Color(r, g, b, 1); }>(lua, "rgb");
        bind<+[](std::string_view hex) { return Misc::Color::fromHex(hex); }>(lua, "hex");
        bind<commaColor>(lua, "commaString");
        wrapReadOnly(lua);
        lua_setfield(lua, -2, "color");

        lua_newtable(lua);
        pushMathValue(lua, asTransform(glm::quat(1, 0, 0, 0)));
        lua_setfield(lua, -2, "identity");
        Binding::setFunction<matrixTransform<false>>(lua, "move");
        Binding::setFunction<matrixTransform<true>>(lua, "scale");
        bind<+[](float angle, Vec3 axis) {
            const float length = glm::length(axis);
            return asTransform(length < 1e-7f ? glm::quat(1, 0, 0, 0) : glm::angleAxis(angle, axis / length));
        }>(lua, "rotate");
        bind<+[](float a) { return asTransform(glm::angleAxis(a, Vec3(-1, 0, 0))); }>(lua, "rotateX");
        bind<+[](float a) { return asTransform(glm::angleAxis(a, Vec3(0, -1, 0))); }>(lua, "rotateY");
        bind<+[](float a) { return asTransform(glm::angleAxis(a, Vec3(0, 0, -1))); }>(lua, "rotateZ");
        wrapReadOnly(lua);
        lua_setfield(lua, -2, "transform");
    }
}
