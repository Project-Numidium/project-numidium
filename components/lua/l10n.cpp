#include "l10n.hpp"

#include "binding.hpp"

#include <components/debug/debuglog.hpp>
#include <components/l10n/manager.hpp>

#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

namespace
{
    using L10nContext = std::shared_ptr<const L10n::MessageBundles>;
    constexpr char contextMetatable[] = "L10nContext";

    void getICUArgs(lua_State* lua, std::string_view messageId, std::vector<icu::UnicodeString>& argNames,
        std::vector<icu::Formattable>& args)
    {
        lua_pushnil(lua);
        while (lua_next(lua, 3) != 0)
        {
            const std::string_view name = LuaUtil::Binding::checkString(lua, -2);
            const int type = lua_type(lua, -1);
            if (type == LUA_TSTRING)
            {
                args.emplace_back(icu::UnicodeString::fromUTF8(lua_tostring(lua, -1)));
                argNames.push_back(L10n::toUnicode(name));
            }
            else if (type == LUA_TNUMBER)
            {
                args.emplace_back(lua_tonumber(lua, -1));
                argNames.push_back(L10n::toUnicode(name));
            }
            else
            {
                Log(Debug::Error) << "Unrecognized argument type for key \"" << name << "\" when formatting message \""
                                  << messageId << "\"";
            }
            lua_pop(lua, 1);
        }
    }

    int formatMessage(lua_State* lua)
    {
        const auto& context = *static_cast<const L10nContext*>(luaL_checkudata(lua, 1, contextMetatable));
        const std::string_view key = LuaUtil::Binding::checkString(lua, 2);
        std::vector<icu::Formattable> argValues;
        std::vector<icu::UnicodeString> argNames;
        if (!lua_isnoneornil(lua, 3))
        {
            if (lua_type(lua, 3) != LUA_TTABLE)
                throw std::runtime_error("formatting arguments must be a table");
            getICUArgs(lua, key, argNames, argValues);
        }
        LuaUtil::Binding::pushString(lua, context->formatMessage(key, argNames, argValues));
        return 1;
    }

    int loadContext(lua_State* lua)
    {
        auto* manager = static_cast<L10n::Manager*>(lua_touserdata(lua, lua_upvalueindex(1)));
        const std::string_view name = LuaUtil::Binding::checkString(lua, 1);
        L10nContext context = lua_isnoneornil(lua, 2)
            ? manager->getContext(name)
            : manager->getContext(name, std::string(LuaUtil::Binding::checkString(lua, 2)));
        LuaUtil::Binding::pushUserdata(lua, contextMetatable, std::move(context));
        return 1;
    }
}

namespace LuaUtil
{
    void pushL10nLoader(lua_State* lua, L10n::Manager* manager)
    {
        if (luaL_newmetatable(lua, contextMetatable))
            Binding::setFunction<formatMessage>(lua, "__call");
        lua_pop(lua, 1);
        lua_pushlightuserdata(lua, manager);
        Binding::pushFunction<loadContext>(lua, 1);
    }
}
