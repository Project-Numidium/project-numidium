#include "fontservice.hpp"

#include "../../datatypes/layoutvalues.hpp"

#include <algorithm>
#include <cmath>
#include <optional>

#include <MyGUI_FontManager.h>
#include <MyGUI_RenderManager.h>
#include <MyGUI_ResourceManager.h>
#include <MyGUI_ResourceTrueTypeFont.h>
#include <MyGUI_TextIterator.h>
#include <MyGUI_TextView.h>

#include <components/fontloader/fontloader.hpp>
#include <components/lua/binding.hpp>

#include "../../../mwbase/environment.hpp"
#include "../../../mwgui/windowmanagerimp.hpp"

namespace LuaV2
{
    using namespace LuaUtil::Binding;

    namespace
    {
        int registerFont(lua_State* state)
        {
            luaL_checktype(state, 2, LUA_TTABLE);
            lua_rawgetfield(state, 2, "Name");
            const auto name = checkString(state, -1);
            lua_rawgetfield(state, 2, "Source");
            const auto source = checkString(state, -1);
            lua_rawgetfield(state, 2, "BaselineOffset");
            const float baselineOffset = lua_isnil(state, -1) ? 0.f : static_cast<float>(checkNumber(state, -1));
            auto& windows = static_cast<MWGui::WindowManager&>(*MWBase::Environment::get().getWindowManager());
            windows.getFontLoader().registerFont(name, source, baselineOffset);
            pushString(state, name);
            return 1;
        }

        int indexService(lua_State* state)
        {
            if (checkString(state, 2) == "DefaultFont")
                pushString(state, MyGUI::FontManager::getInstance().getDefaultFont());
            else
            {
                lua_pushvalue(state, 2);
                lua_rawget(state, lua_upvalueindex(1));
            }
            return 1;
        }

        int assignService(lua_State* state)
        {
            if (checkString(state, 2) != "DefaultFont")
                throw std::invalid_argument("Only FontService.DefaultFont is writable");
            auto& font = getUiFont(checkString(state, 3));
            MyGUI::FontManager::getInstance().setDefaultFont(font.getResourceName());
            return 0;
        }

        int getFonts(lua_State* state);
        int measureText(lua_State* state);
        int wrapText(lua_State* state);
    }

    void registerFontService(lua_State* lua)
    {
        lua_newtable(lua);
        lua_newtable(lua);
        lua_newtable(lua);
        setFunction<registerFont>(lua, "RegisterFont");
        setFunction<getFonts>(lua, "GetFonts");
        setFunction<measureText>(lua, "MeasureText");
        setFunction<wrapText>(lua, "WrapText");
        lua_setreadonly(lua, -1, true);
        setFunction<indexService>(lua, "__index", 1);
        setFunction<assignService>(lua, "__newindex");
        lua_pushboolean(lua, false);
        lua_setfield(lua, -2, "__metatable");
        lua_setmetatable(lua, -2);
        lua_setfield(lua, -2, "FontService");
    }

    MyGUI::IFont& getUiFont(std::string_view name)
    {
        if (name == "Default")
        {
            if (auto* font = MyGUI::FontManager::getInstance().getByName(name))
                return *font;
        }
        else if (auto* resource = MyGUI::ResourceManager::getInstance().getByName(name, false))
        {
            if (auto* font = resource->castType<MyGUI::IFont>(false))
                return *font;
        }
        throw std::runtime_error(std::format("Unknown UI font '{}'", name));
    }

    int getUiFontHeight(const MyGUI::IFont& font)
    {
        // FontLoader supersamples TrueType atlases. Layout and Luau TextSize use
        // logical pixels, and MyGUI scales the finished triangles for the display.
        const int height = font.getDefaultHeight();
        if (!dynamic_cast<const MyGUI::ResourceTrueTypeFont*>(&font))
            return height;
        const auto windows = MWBase::Environment::get().getWindowManager();
        const int factor = std::max(1, static_cast<int>(std::ceil(windows->getScalingFactor())));
        return std::max(1, (height + factor / 2) / factor);
    }

    int readTextSize(lua_State* lua, int index)
    {
        const int size = LuaUtil::Binding::checkInteger<unsigned short>(lua, index);
        if (size == 0)
            throw std::runtime_error("TextSize must be positive");
        return size;
    }

    MyGUI::IntSize measureUiText(std::string_view text, std::string_view fontName, std::optional<int> textSize)
    {
        auto& font = getUiFont(fontName);
        MyGUI::TextView layout;
        layout.update(MyGUI::TextIterator::toTagsString(MyGUI::UString(text)), &font,
            textSize.value_or(getUiFontHeight(font)), MyGUI::Align::Left,
            MyGUI::RenderManager::getInstance().getVertexFormat());
        return layout.getViewSize();
    }

    std::string wrapUiText(std::string_view text, std::string_view fontName, std::optional<int> textSize, int width)
    {
        // MyGUI's word wrap skips the overflowing character when a word has no break point.
        // Insert breaks in a display copy so even long names and scripts without spaces keep every glyph.
        auto& font = getUiFont(fontName);
        const float scale = static_cast<float>(textSize.value_or(getUiFontHeight(font))) / font.getDefaultHeight();
        const MyGUI::UString source(text);
        MyGUI::UString result;
        std::size_t start = 0;
        std::size_t space = MyGUI::UString::npos;
        float advance = 0;
        MyGUI::Char previous = 0;
        for (std::size_t i = 0; i < source.size(); ++i)
        {
            const auto character = source[i];
            if (character == U'\n' || character == U'\r' || character == U'\u0085')
            {
                result.append(source.substr(start, i - start + 1));
                start = i + 1;
            }
            else
            {
                if (character == U' ' || character == U'\t')
                    space = i;
                const auto* glyph = font.getGlyphInfo(character);
                if (glyph)
                {
                    const float kerning = previous ? font.getKerning(previous, character) : 0;
                    advance += glyph->advance * scale + kerning * scale;
                }
                previous = glyph ? character : 0;
                if (advance <= width || i == start)
                    continue;

                const bool splitWord = space == MyGUI::UString::npos;
                const auto end = splitWord ? i : space;
                result.append(source.substr(start, end - start));
                result.push_back(U'\n');
                start = splitWord ? end : end + 1;
                i = start - 1;
            }

            space = MyGUI::UString::npos;
            advance = 0;
            previous = 0;
        }

        result.append(source.substr(start));
        return result.asUTF8();
    }

    namespace
    {
        int getFonts(lua_State* state)
        {
            lua_newtable(state);
            int index = 0;
            if (MyGUI::FontManager::getInstance().getByName("Default"))
            {
                lua_pushliteral(state, "Default");
                lua_rawseti(state, -2, ++index);
            }
            for (const auto& [name, resource] : MyGUI::ResourceManager::getInstance().getResources())
            {
                if (name == "Default" || !resource->castType<MyGUI::IFont>(false))
                    continue;
                pushString(state, name);
                lua_rawseti(state, -2, ++index);
            }
            lua_setreadonly(state, -1, true);
            return 1;
        }

        struct TextOptions
        {
            std::string mFont = "Default";
            std::optional<int> mSize;
        };

        TextOptions readOptions(lua_State* state, int index)
        {
            TextOptions options;
            if (lua_isnoneornil(state, index))
                return options;

            luaL_checktype(state, index, LUA_TTABLE);
            lua_rawgetfield(state, index, "Font");
            if (!lua_isnil(state, -1))
                options.mFont = checkString(state, -1);
            lua_pop(state, 1);
            lua_rawgetfield(state, index, "TextSize");
            if (!lua_isnil(state, -1))
                options.mSize = readTextSize(state, -1);
            lua_pop(state, 1);
            return options;
        }

        int wrapText(lua_State* state)
        {
            const auto text = checkString(state, 2);
            const int width = checkInteger<unsigned short>(state, 3);
            if (width == 0)
                throw std::runtime_error("Wrap width must be positive");
            const auto options = readOptions(state, 4);
            pushString(state, wrapUiText(text, options.mFont, options.mSize, width));
            return 1;
        }

        int measureText(lua_State* state)
        {
            const auto text = checkString(state, 2);
            const auto options = readOptions(state, 3);
            const auto size = measureUiText(text, options.mFont, options.mSize);
            pushPixelVector(state, { size.width, size.height });
            return 1;
        }
    }
}
