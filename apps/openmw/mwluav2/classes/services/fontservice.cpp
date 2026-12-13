#include "fontservice.hpp"

#include "../../datatypes/layoutvalues.hpp"

#include <optional>

#include <MyGUI_FontManager.h>
#include <MyGUI_RenderManager.h>
#include <MyGUI_ResourceManager.h>
#include <MyGUI_TextIterator.h>
#include <MyGUI_TextView.h>

#include <components/lua/binding.hpp>

namespace LuaV2
{
    using namespace LuaUtil::Binding;

    namespace
    {
        int getFonts(lua_State* state);
        int measureText(lua_State* state);
    }

    void registerFontService(lua_State* lua)
    {
        lua_newtable(lua);
        setFunction<getFonts>(lua, "GetFonts");
        setFunction<measureText>(lua, "MeasureText");
        lua_setreadonly(lua, -1, true);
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
            textSize.value_or(font.getDefaultHeight()), MyGUI::Align::Left,
            MyGUI::RenderManager::getInstance().getVertexFormat());
        return layout.getViewSize();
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

        int measureText(lua_State* state)
        {
            const auto text = checkString(state, 2);
            std::string fontName = "Default";
            std::optional<int> textSize;
            if (!lua_isnoneornil(state, 3))
            {
                luaL_checktype(state, 3, LUA_TTABLE);
                lua_rawgetfield(state, 3, "Font");
                if (!lua_isnil(state, -1))
                    fontName = checkString(state, -1);
                lua_pop(state, 1);
                lua_rawgetfield(state, 3, "TextSize");
                if (!lua_isnil(state, -1))
                    textSize = readTextSize(state, -1);
                lua_pop(state, 1);
            }

            const auto size = measureUiText(text, fontName, textSize);
            pushPixelVector(state, { size.width, size.height });
            return 1;
        }
    }
}
