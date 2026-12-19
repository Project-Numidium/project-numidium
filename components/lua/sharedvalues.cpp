#include "sharedvalues.hpp"

#include "binding.hpp"
#include "shapes/box.hpp"

#include <components/esm/refid.hpp>
#include <components/esm3/cellref.hpp>

#include <memory>
#include <type_traits>

namespace LuaUtil
{
    namespace
    {
        template <class T>
        constexpr const char* metatableName();
        template <>
        constexpr const char* metatableName<Vec2>()
        {
            return "Vec2";
        }
        template <>
        constexpr const char* metatableName<Vec3>()
        {
            return "Vec3";
        }
        template <>
        constexpr const char* metatableName<Vec4>()
        {
            return "Vec4";
        }
        template <>
        constexpr const char* metatableName<TransformM>()
        {
            return "TransformM";
        }
        template <>
        constexpr const char* metatableName<TransformQ>()
        {
            return "TransformQ";
        }
        template <>
        constexpr const char* metatableName<Misc::Color>()
        {
            return "Color";
        }
        template <>
        constexpr const char* metatableName<Box>()
        {
            return "Box";
        }
        template <>
        constexpr const char* metatableName<ESM::RefNum>()
        {
            return "Numidium.RefNum";
        }

        template <class T>
        std::optional<T> readValue(lua_State* lua, int index)
        {
            if (const auto* storage = static_cast<const T*>(Binding::testUserdata(lua, index, metatableName<T>())))
                return *storage;
            return std::nullopt;
        }

        template <class T>
        void pushValue(lua_State* lua, const T& value)
        {
            static_assert(std::is_trivially_destructible_v<T> && std::is_nothrow_copy_constructible_v<T>);
            luaL_newmetatable(lua, metatableName<T>());
            std::construct_at(static_cast<T*>(lua_newuserdata(lua, sizeof(T))), value);
            lua_insert(lua, -2);
            lua_setmetatable(lua, -2);
        }
    }

    std::optional<SharedValue> readSharedValue(lua_State* lua, int index)
    {
        if (auto value = readValue<Vec2>(lua, index))
            return *value;
        if (auto value = readValue<Vec3>(lua, index))
            return *value;
        if (auto value = readValue<Vec4>(lua, index))
            return *value;
        if (auto value = readValue<TransformM>(lua, index))
            return *value;
        if (auto value = readValue<TransformQ>(lua, index))
            return *value;
        if (auto value = readValue<Misc::Color>(lua, index))
            return *value;
        return std::nullopt;
    }

    void pushSharedValue(lua_State* lua, const SharedValue& value)
    {
        std::visit([lua](const auto& item) { pushValue(lua, item); }, value);
    }

    ESM::RefNum readRefNumValue(lua_State* lua, int index)
    {
        if (auto value = readValue<ESM::RefNum>(lua, index))
            return *value;
        throw std::runtime_error("Expected a RefNum userdata");
    }

    void pushRefNumValue(lua_State* lua, const ESM::RefNum& value)
    {
        pushValue(lua, value);
    }

    void pushRefId(lua_State* lua, const ESM::RefId& id)
    {
        if (id.empty())
            lua_pushnil(lua);
        else
            Binding::pushString(lua, id.serializeText());
    }

    template <class T>
    std::optional<T> readMathValue(lua_State* lua, int index)
    {
        return readValue<T>(lua, index);
    }

    template <class T>
    void pushMathValue(lua_State* lua, const T& value)
    {
        pushValue(lua, value);
    }

    template <class T>
    void pushMathMetatable(lua_State* lua)
    {
        luaL_newmetatable(lua, metatableName<T>());
    }

#define NUMIDIUM_INSTANTIATE_MATH_VALUE(T)                                                                               \
    template std::optional<T> readMathValue<T>(lua_State*, int);                                                       \
    template void pushMathValue<T>(lua_State*, const T&);                                                              \
    template void pushMathMetatable<T>(lua_State*);

    NUMIDIUM_INSTANTIATE_MATH_VALUE(Vec2)
    NUMIDIUM_INSTANTIATE_MATH_VALUE(Vec3)
    NUMIDIUM_INSTANTIATE_MATH_VALUE(Vec4)
    NUMIDIUM_INSTANTIATE_MATH_VALUE(Box)
    NUMIDIUM_INSTANTIATE_MATH_VALUE(Misc::Color)
    NUMIDIUM_INSTANTIATE_MATH_VALUE(TransformM)
    NUMIDIUM_INSTANTIATE_MATH_VALUE(TransformQ)
#undef NUMIDIUM_INSTANTIATE_MATH_VALUE
}
