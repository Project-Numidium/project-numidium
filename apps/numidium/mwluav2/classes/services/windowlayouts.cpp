#include "windowlayouts.hpp"

#include <components/lua/binding.hpp>
#include <components/misc/strings/conversion.hpp>
#include <components/settings/settings.hpp>

#include <algorithm>
#include <array>
#include <format>
#include <stdexcept>
#include <string>
#include <string_view>

namespace LuaV2
{
    using namespace LuaUtil::Binding;

    namespace
    {
        int getWindowBounds(lua_State* lua);
        int setWindowBounds(lua_State* lua);
        int toggleMaximized(lua_State* lua);
        int importWindowLayout(lua_State* lua);
    }

    void registerWindowLayouts(lua_State* lua)
    {
        setFunction<getWindowBounds>(lua, "GetWindowBounds");
        setFunction<setWindowBounds>(lua, "SetWindowBounds");
        setFunction<toggleMaximized>(lua, "ToggleMaximized");
        setFunction<importWindowLayout>(lua, "ImportWindowLayout");
    }

    namespace
    {
        using Settings::Manager;

        constexpr std::string_view category = "Window Layouts";
        constexpr std::string_view identifierChars = "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-";
        constexpr std::array fields{ " x", " y", " w", " h" };

        bool validName(std::string_view name, char separator)
        {
            return !name.empty() && name.size() <= 256 && name.front() != separator && name.back() != separator
                && std::ranges::all_of(name, [separator](char ch) {
                       return ch == separator || identifierChars.find(ch) != identifierChars.npos;
                   });
        }

        std::string layoutName(lua_State* lua)
        {
            const auto name = checkString(lua, 2);
            if (!validName(name, '.') || name.find('.') == name.npos || name.find("..") != name.npos)
                throw std::invalid_argument("Expected a namespaced window identifier such as ModName.Window");
            return std::string(name);
        }

        bool hasSetting(const std::string& key)
        {
            const auto entry = std::make_pair(category, std::string_view(key));
            return Manager::mUserSettings.contains(entry) || Manager::mDefaultSettings.contains(entry);
        }

        bool isMaximized(const std::string& name)
        {
            const auto key = name + " maximized";
            return hasSetting(key) && Manager::getBool(key, category);
        }

        int getWindowBounds(lua_State* lua)
        {
            const auto name = layoutName(lua);
            const bool maximized = isMaximized(name);
            const auto prefix = maximized ? name + " maximized" : name;
            for (const auto* field : fields)
            {
                const auto key = prefix + field;
                if (hasSetting(key))
                {
                    const auto value = Misc::StringUtils::toNumeric<double>(Manager::getString(key, category));
                    if (value && *value >= 0 && *value <= 1)
                    {
                        lua_pushnumber(lua, *value);
                        continue;
                    }
                }
                lua_pushnil(lua);
            }
            lua_pushboolean(lua, maximized);
            return 5;
        }

        int setWindowBounds(lua_State* lua)
        {
            const auto name = layoutName(lua);
            const double x = checkNumber(lua, 3);
            const double y = checkNumber(lua, 4);
            const double width = checkNumber(lua, 5);
            const double height = checkNumber(lua, 6);
            if (!(x >= 0 && y >= 0 && width > 0 && height > 0 && width <= 1 && height <= 1
                    && x + width <= 1.000001 && y + height <= 1.000001))
                throw std::invalid_argument("Expected window bounds within the viewport");

            const auto prefix = isMaximized(name) ? name + " maximized" : name;
            const std::array values{ x, y, width, height };
            for (std::size_t i = 0; i < fields.size(); ++i)
                Manager::setString(prefix + fields[i], category, std::format("{}", values[i]));
            return 0;
        }

        int toggleMaximized(lua_State* lua)
        {
            const auto name = layoutName(lua);
            const bool maximized = !isMaximized(name);
            Manager::setBool(name + " maximized", category, maximized);
            lua_pushboolean(lua, maximized);
            return 1;
        }

        int importWindowLayout(lua_State* lua)
        {
            const auto name = layoutName(lua);
            const std::string previous(checkString(lua, 3));
            if (!validName(previous, ' '))
                throw std::invalid_argument("Invalid legacy window name");

            // Only copy explicit user preferences. The old native defaults must not override script defaults.
            for (const auto* suffix : { " x", " y", " w", " h", " maximized", " maximized x", " maximized y",
                     " maximized w", " maximized h" })
            {
                const auto it = Manager::mUserSettings.find({ "Windows", previous + suffix });
                if (it != Manager::mUserSettings.end() && !hasSetting(name + suffix))
                    Manager::setString(name + suffix, category, it->second);
            }
            return 0;
        }
    }
}
