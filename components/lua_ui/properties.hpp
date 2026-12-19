#ifndef NUMIDIUM_LUAUI_PROPERTIES
#define NUMIDIUM_LUAUI_PROPERTIES

#include <MyGUI_Colour.h>
#include <MyGUI_Types.h>
#include <optional>
#include <string>

#include <components/lua/binding.hpp>
#include <components/lua/sharedvalues.hpp>
#include <components/misc/color.hpp>

#include "resources.hpp"

namespace LuaUi
{
    template <typename T>
    constexpr bool isMyGuiIntVector()
    {
        return std::is_same<T, MyGUI::IntPoint>() || std::is_same<T, MyGUI::IntSize>();
    }

    template <typename T>
    constexpr bool isMyGuiVector()
    {
        return isMyGuiIntVector<T>() || std::is_same<T, MyGUI::FloatPoint>() || std::is_same<T, MyGUI::FloatSize>();
    }

    template <typename T>
    constexpr bool isMyGuiColor()
    {
        return std::is_same<T, MyGUI::Colour>();
    }

    template <class T>
    std::optional<T> readValue(lua_State* lua, int index)
    {
        if constexpr (std::is_same_v<T, std::string>)
        {
            if (lua_type(lua, index) == LUA_TSTRING)
                return std::string(LuaUtil::Binding::checkString(lua, index));
        }
        else if constexpr (std::is_same_v<T, bool>)
        {
            if (lua_isboolean(lua, index))
                return lua_toboolean(lua, index) != 0;
        }
        else if constexpr (std::is_integral_v<T> || std::is_enum_v<T>)
        {
            if (lua_type(lua, index) == LUA_TNUMBER)
            {
                using Number = std::conditional_t<std::is_enum_v<T>, int, T>;
                const auto value = lua_tonumber(lua, index);
                const auto limit = std::ldexp(lua_Number{ 1 }, std::numeric_limits<Number>::digits);
                if (value >= (std::is_signed_v<Number> ? -limit : 0) && value < limit && std::trunc(value) == value)
                    return static_cast<T>(static_cast<Number>(value));
            }
        }
        else if constexpr (std::is_floating_point_v<T>)
        {
            if (lua_type(lua, index) == LUA_TNUMBER)
                return static_cast<T>(lua_tonumber(lua, index));
        }
        else if constexpr (isMyGuiVector<T>())
        {
            if (const auto value = LuaUtil::readMathValue<glm::vec2>(lua, index))
            {
                if constexpr (isMyGuiIntVector<T>())
                    return T(static_cast<int>(value->x), static_cast<int>(value->y));
                else
                    return T(value->x, value->y);
            }
        }
        else if constexpr (isMyGuiColor<T>())
        {
            if (const auto color = LuaUtil::readMathValue<Misc::Color>(lua, index))
                return T(color->r(), color->g(), color->b(), color->a());
        }
        else if constexpr (std::is_same_v<T, TextureResource*>)
        {
            if (auto texture = readResource<TextureResource>(lua, index, textureType))
                return texture.get();
        }
        else if constexpr (std::is_same_v<T, CursorResource*>)
        {
            if (auto cursor = readResource<CursorResource>(lua, index, cursorType))
                return cursor.get();
        }
        else
            return LuaUtil::readMathValue<T>(lua, index);
        return std::nullopt;
    }

    inline void pushField(lua_State* lua, int index, std::string_view name)
    {
        if (!lua_istable(lua, index))
            lua_pushnil(lua);
        else
        {
            index = LuaUtil::Binding::absoluteIndex(lua, index);
            LuaUtil::Binding::pushString(lua, name);
            lua_gettable(lua, index);
        }
    }

    template <class T>
    std::optional<T> parseValue(
        const LuaUtil::Binding::RegistryRef& table, std::string_view field, std::string_view errorPrefix)
    {
        if (!table)
            return std::nullopt;

        lua_State* lua = table.state();
        std::optional<T> result;
        auto parse = [&](lua_State* state) {
            table.push(state);
            pushField(state, -1, field);
            if (lua_isnil(state, -1))
                return;
            result = readValue<T>(state, -1);
            if (!result)
            {
                const char* value = lua_tostring(state, -1);
                throw std::logic_error(std::format("{} \"{}\" has an invalid value \"{}\"", errorPrefix, field,
                    value ? value : lua_typename(state, lua_type(state, -1))));
            }
        };
        LuaUtil::Binding::protectedCall(
            lua, [](lua_State* state, void* data) { (*static_cast<decltype(parse)*>(data))(state); }, &parse);
        return result;
    }

    template <class T>
    T parseProperty(const LuaUtil::Binding::RegistryRef& props, const LuaUtil::Binding::RegistryRef& templateProps,
        std::string_view field, const T& defaultValue)
    {
        const auto prop = parseValue<T>(props, field, "Property");
        const auto templateProp = parseValue<T>(templateProps, field, "Template property");
        return prop ? *prop : templateProp.value_or(defaultValue);
    }

    template <class T>
    T parseExternal(const LuaUtil::Binding::RegistryRef& external, std::string_view field, const T& defaultValue)
    {
        return parseValue<T>(external, field, "External value").value_or(defaultValue);
    }
}

#endif // !NUMIDIUM_LUAUI_PROPERTIES
