#ifndef NUMIDIUM_LUAUI_SCRIPTSETTINGS
#define NUMIDIUM_LUAUI_SCRIPTSETTINGS

#include <memory>
#include <optional>
#include <string>

namespace LuaUi
{
    class LuaAdapter;
    struct Element;
    struct ScriptSettingsPage
    {
        size_t mId = 0;
        std::string mName;
        std::string mSearchHints;
        std::shared_ptr<Element> mElement;
    };
    size_t scriptSettingsPageCount();
    size_t scriptSettingsRevision();
    std::optional<size_t> scriptSettingsPageIndex(size_t id);
    ScriptSettingsPage scriptSettingsPageAt(size_t index);
    void ensureScriptSettingsPage(size_t index);
    void attachPageAt(size_t index, LuaAdapter* adapter);
}

#endif // !NUMIDIUM_LUAUI_SCRIPTSETTINGS
