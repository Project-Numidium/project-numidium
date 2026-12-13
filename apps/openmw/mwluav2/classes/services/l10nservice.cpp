#include "l10nservice.hpp"

#include <algorithm>

#include <components/l10n/manager.hpp>
#include <components/lua/binding.hpp>
#include <components/lua/l10n.hpp>

#include "../../../mwbase/environment.hpp"

namespace LuaV2
{
    using namespace LuaUtil::Binding;

    namespace
    {
        int getAvailableLocales(lua_State* state);
    }

    void registerL10nService(lua_State* lua)
    {
        lua_newtable(lua);
        LuaUtil::pushL10nLoader(lua, MWBase::Environment::get().getL10nManager());
        lua_setfield(lua, -2, "GetContext");
        setFunction<getAvailableLocales>(lua, "GetAvailableLocales");
        lua_setreadonly(lua, -1, true);
        lua_setfield(lua, -2, "L10NService");
    }

    namespace
    {
        int getAvailableLocales(lua_State* state)
        {
            const auto l10n = MWBase::Environment::get().getL10nManager();
            const auto& active = l10n->getPreferredLocales();
            const auto primary = std::ranges::find_if(
                active, [](const icu::Locale& locale) { return std::string_view(locale.getName()) != "gmst"; });
            const auto displayLocale = primary == active.end() ? icu::Locale("en") : *primary;
            const auto available = l10n->getAvailableLocales();
            lua_createtable(state, static_cast<int>(available.size()), 0);
            int index = 0;
            for (const auto& code : available)
            {
                icu::UnicodeString label;
                icu::Locale(code.c_str()).getDisplayName(displayLocale, label);
                std::string name;
                label.toUTF8String(name);
                lua_createtable(state, 0, 2);
                pushString(state, code);
                lua_setfield(state, -2, "Code");
                pushString(state, name);
                lua_setfield(state, -2, "DisplayName");
                lua_setreadonly(state, -1, true);
                lua_rawseti(state, -2, ++index);
            }
            lua_setreadonly(state, -1, true);
            return 1;
        }
    }
}
