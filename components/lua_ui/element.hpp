#ifndef NUMIDIUM_LUAUI_ELEMENT
#define NUMIDIUM_LUAUI_ELEMENT

#include <map>
#include <memory>
#include <vector>

#include "widget.hpp"

namespace LuaUi
{
    class LuaAdapter;
    struct Element
    {
        static std::shared_ptr<Element> make(
            lua_State* lua, int layout, bool menu, int options = 0, ResourceManager* resources = nullptr);
        static void erase(Element* element);

        template <class Callback>
        static void forEach(bool menu, Callback callback)
        {
            auto& container = menu ? sMenuElements : sGameElements;
            for (auto& [_, element] : container)
                callback(element.get());
        }

        template <class Callback>
        static void forEachShared(bool menu, Callback callback)
        {
            auto& container = menu ? sMenuElements : sGameElements;
            for (auto& [_, element] : container)
                callback(element);
        }

        static const std::vector<std::string_view>& allLayoutProperties();

        WidgetExtension* mRoot;
        LuaUtil::Binding::RegistryRef mLayout;
        std::string mLayer;
        LuaAdapter* mAdapter = nullptr;
        bool mWarnedOnce{ false };

        // From options
        bool mNoWarnUnused{ false };

        enum State
        {
            New,
            Created,
            Update,
            Destroy,
            Destroyed,
        };
        State mState;

        void create(uint64_t dept = 0);

        void update();

        void destroy();

        friend void clearGameInterface();
        friend void clearMenuInterface();

        void checkWarnings();

    private:
        Element(lua_State* lua, int layout, bool menu, int options, ResourceManager* resources);
        bool mMenu;
        ResourceManager* mResources;
        static std::map<Element*, std::shared_ptr<Element>> sGameElements;
        static std::map<Element*, std::shared_ptr<Element>> sMenuElements;
    };
    std::shared_ptr<Element> readElement(lua_State* lua, int index);
    void pushElement(lua_State* lua, std::shared_ptr<Element> element);
    inline constexpr char elementType[] = "Numidium.Ui.Element";
}

#endif // !NUMIDIUM_LUAUI_ELEMENT
