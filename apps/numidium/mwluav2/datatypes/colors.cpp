#include "colors.hpp"

#include <algorithm>
#include <cmath>

#include <components/lua/binding.hpp>
#include <components/lua/sharedvalues.hpp>
#include <components/luav2/content.hpp>

namespace LuaV2
{
    namespace
    {
        int fromRgb(lua_State* lua);
        int fromHsl(lua_State* lua);
        int fromHex(lua_State* lua);
    }

    void registerColors(lua_State* lua)
    {
        using namespace LuaUtil::Binding;
        // Title scripts can use Color methods before any TES3 content initializes the shared metatables.
        pushMathValues(lua);
        lua_pop(lua, 1);

        lua_newtable(lua);
        setFunction<fromRgb>(lua, "FromRGB");
        setFunction<fromHsl>(lua, "FromHSL");
        setFunction<fromHex>(lua, "FromHex");
        lua_setreadonly(lua, -1, true);
        lua_setfield(lua, -2, "Colors");
    }

    namespace
    {
        using namespace LuaUtil::Binding;

        double readComponent(lua_State* lua, int index, double maximum)
        {
            const double value = checkNumber(lua, index);
            if (!(value >= 0 && value <= maximum))
                throw std::runtime_error(std::format("Color component must be between 0 and {}", maximum));
            return value;
        }

        int fromRgb(lua_State* lua)
        {
            const auto red = static_cast<float>(readComponent(lua, 2, 255) / 255);
            const auto green = static_cast<float>(readComponent(lua, 3, 255) / 255);
            const auto blue = static_cast<float>(readComponent(lua, 4, 255) / 255);
            LuaUtil::pushMathValue(lua, Misc::Color(red, green, blue, 1));
            return 1;
        }

        int fromHsl(lua_State* lua)
        {
            const double hue = checkNumber(lua, 2);
            if (!std::isfinite(hue))
                throw std::runtime_error("Hue must be finite");
            const double saturation = readComponent(lua, 3, 1);
            const double lightness = readComponent(lua, 4, 1);
            const double degrees = std::fmod(hue, 360);
            const double turn = (degrees < 0 ? degrees + 360 : degrees) / 30;
            const double chroma = saturation * std::min(lightness, 1 - lightness);
            // The offsets sample the HSL channel curve at the red, green, and blue phases.
            const auto channel = [&](double offset) {
                const double phase = std::fmod(offset + turn, 12);
                const double weight = std::max(-1.0, std::min({ phase - 3, 9 - phase, 1.0 }));
                return static_cast<float>(lightness - chroma * weight);
            };
            LuaUtil::pushMathValue(lua, Misc::Color(channel(0), channel(8), channel(4), 1));
            return 1;
        }

        int fromHex(lua_State* lua)
        {
            const auto hex = checkString(lua, 2);
            if (hex.size() != 7 || hex.front() != '#'
                || hex.find_first_not_of("0123456789abcdefABCDEF", 1) != std::string_view::npos)
                throw std::runtime_error("Expected a color in #RRGGBB format");
            LuaUtil::pushMathValue(lua, Misc::Color::fromHex(hex.substr(1)));
            return 1;
        }
    }

}
