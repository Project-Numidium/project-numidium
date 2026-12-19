#include "l10nservice.hpp"

#include <algorithm>

#include <components/fallback/fallback.hpp>
#include <components/l10n/manager.hpp>
#include <components/lua/binding.hpp>
#include <components/lua/l10n.hpp>

#include "../../../mwbase/environment.hpp"
#include "../../../mwbase/windowmanager.hpp"

namespace LuaV2
{
    using namespace LuaUtil::Binding;

    namespace
    {
        int getAvailableLocales(lua_State* state);
        int getGameString(lua_State* state);
        int getFallbackString(lua_State* state);
    }

    void registerFallbackStrings(lua_State* lua)
    {
        // Configuration is immutable and independent of the ESM store.
        lua_newtable(lua);
        setFunction<getFallbackString>(lua, "GetFallbackString");
        lua_setreadonly(lua, -1, true);
        lua_setfield(lua, -2, "L10NService");
    }

    void registerL10nService(lua_State* lua)
    {
        lua_getfield(lua, -1, "L10NService");
        lua_setreadonly(lua, -1, false);
        LuaUtil::pushL10nLoader(lua, MWBase::Environment::get().getL10nManager());
        lua_setfield(lua, -2, "GetContext");
        setFunction<getGameString>(lua, "GetGameString");
        setFunction<getAvailableLocales>(lua, "GetAvailableLocales");
        lua_setreadonly(lua, -1, true);
        lua_pop(lua, 1);
    }

    namespace
    {
        int getGameString(lua_State* state)
        {
            const auto key = checkString(state, 2);
            const auto fallback = checkString(state, 3);
            pushString(state, MWBase::Environment::get().getWindowManager()->getGameSettingString(key, fallback));
            return 1;
        }

        int getFallbackString(lua_State* state)
        {
            pushString(state, Fallback::Map::getString(checkString(state, 2)));
            return 1;
        }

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
