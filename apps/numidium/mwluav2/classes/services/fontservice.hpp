#ifndef NUMIDIUM_MWLUAV2_CLASSES_SERVICES_FONTSERVICE_HPP
#define NUMIDIUM_MWLUAV2_CLASSES_SERVICES_FONTSERVICE_HPP

#include <optional>
#include <string>
#include <string_view>

#include <MyGUI_Types.h>

struct lua_State;

namespace MyGUI
{
    class IFont;
}

namespace LuaV2
{
    void registerFontService(lua_State* lua);
    MyGUI::IFont& getUiFont(std::string_view name);
    int getUiFontHeight(const MyGUI::IFont& font);
    MyGUI::IntSize measureUiText(std::string_view text, std::string_view fontName, std::optional<int> textSize);
    std::string wrapUiText(std::string_view text, std::string_view fontName, std::optional<int> textSize, int width);
    int readTextSize(lua_State* lua, int index);
}

#endif
