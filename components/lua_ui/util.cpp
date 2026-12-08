#include "util.hpp"

#include <ranges>
#include <unordered_set>

#include <MyGUI_FactoryManager.h>

#include "adapter.hpp"
#include "container.hpp"
#include "flex.hpp"
#include "image.hpp"
#include "text.hpp"
#include "textedit.hpp"
#include "widget.hpp"
#include "window.hpp"

#include "element.hpp"

namespace LuaUi
{

    void registerAllWidgets()
    {
        MyGUI::FactoryManager::getInstance().registerFactory<LuaAdapter>("Widget");
        MyGUI::FactoryManager::getInstance().registerFactory<LuaWidget>("Widget");
        MyGUI::FactoryManager::getInstance().registerFactory<LuaText>("Widget");
        MyGUI::FactoryManager::getInstance().registerFactory<LuaTextEdit>("Widget");
        MyGUI::FactoryManager::getInstance().registerFactory<LuaWindow>("Widget");
        MyGUI::FactoryManager::getInstance().registerFactory<LuaImage>("Widget");
        MyGUI::FactoryManager::getInstance().registerFactory<LuaTileRect>("BasisSkin");
        MyGUI::FactoryManager::getInstance().registerFactory<LuaContainer>("Widget");
        MyGUI::FactoryManager::getInstance().registerFactory<LuaFlex>("Widget");
    }

    const std::unordered_map<std::string, std::string>& widgetTypeToName()
    {
        static std::unordered_map<std::string, std::string> types{
            { "LuaWidget", "Widget" },
            { "LuaText", "Text" },
            { "LuaTextEdit", "TextEdit" },
            { "LuaWindow", "Window" },
            { "LuaImage", "Image" },
            { "LuaFlex", "Flex" },
            { "LuaContainer", "Container" },
        };
        return types;
    }

    void clearGameInterface()
    {
        while (!Element::sGameElements.empty())
            Element::erase(Element::sGameElements.begin()->second.get());
    }

    void clearMenuInterface()
    {
        while (!Element::sMenuElements.empty())
            Element::erase(Element::sMenuElements.begin()->second.get());
    }

    void updateAllElementCoords()
    {
        std::unordered_set<WidgetExtension*> roots;
        auto collectRoot = [&roots](Element* element) {
            if (!element->mRoot)
                return;
            WidgetExtension* root = element->mRoot;
            while (root->getParent())
                root = root->getParent();
            roots.insert(root);
        };
        Element::forEach(false, collectRoot);
        Element::forEach(true, collectRoot);
        for (WidgetExtension* root : roots)
            root->updateCoord();
    }

    bool warnUnused(std::vector<std::string>& warnings, const LuaUtil::Binding::RegistryRef& object,
        const std::string& tableName, const std::vector<std::string_view>& usedKeys, bool generateWarningStrings)
    {
        if (!object)
            return false;
        lua_State* lua = object.state();
        LuaUtil::Binding::StackGuard stack(lua);
        object.push(lua);
        if (!lua_istable(lua, -1))
            return false;
        const int table = lua_gettop(lua);
        const size_t beginningSize = warnings.size();
        lua_pushnil(lua);
        while (lua_next(lua, table) != 0)
        {
            if (lua_type(lua, -2) == LUA_TSTRING)
            {
                const auto key = LuaUtil::Binding::checkString(lua, -2);
                if (std::ranges::find(usedKeys, key) == usedKeys.end())
                {
                    if (!generateWarningStrings)
                        return true;
                    warnings.push_back("unused key '" + std::string(key) + "' in " + tableName);
                }
            }
            lua_pop(lua, 1);
        }
        return beginningSize != warnings.size();
    }
}
