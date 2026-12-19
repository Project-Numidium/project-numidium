#ifndef NUMIDIUM_MWLUAV2_CLASSES_SERVICES_SCRIPTSETTINGSSERVICE_HPP
#define NUMIDIUM_MWLUAV2_CLASSES_SERVICES_SCRIPTSETTINGSSERVICE_HPP

#include <cstddef>
#include <optional>

struct lua_State;

namespace MyGUI
{
    class ScrollView;
}

namespace LuaUi
{
    class LuaAdapter;
}

namespace LuaV2
{
    void registerScriptSettingsService(lua_State* lua);

    class ScriptSettingsView
    {
    public:
        void attachTo(MyGUI::ScrollView& view);
        void update(std::optional<std::size_t> page);
        void clear();

    private:
        MyGUI::ScrollView* mView = nullptr;
        LuaUi::LuaAdapter* mAdapter = nullptr;
        std::optional<std::size_t> mPage;
        std::size_t mRevision = 0;
    };
}

#endif
