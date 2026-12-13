#include "scriptsettings.hpp"

#include <algorithm>
#include <vector>

#include <components/debug/debuglog.hpp>
#include <components/lua/binding.hpp>

#include "adapter.hpp"
#include "element.hpp"
#include "registerscriptsettings.hpp"

namespace LuaUi
{
    namespace
    {
        struct PageRegistration
        {
            size_t mId;
            LuaUtil::Binding::RegistryRef mOptions;
        };
        std::vector<PageRegistration> allPages;
        size_t nextPageId = 1;
        size_t revision = 0;

        std::string readString(lua_State* lua, int options, const char* field)
        {
            lua_getfield(lua, options, field);
            std::string result;
            if (lua_type(lua, -1) == LUA_TSTRING)
                result = LuaUtil::Binding::checkString(lua, -1);
            lua_pop(lua, 1);
            return result;
        }

        std::shared_ptr<Element> readPageElement(lua_State* lua, int options)
        {
            lua_getfield(lua, options, "element");
            auto element = LuaUi::readElement(lua, -1);
            lua_pop(lua, 1);
            return element;
        }
    }

    size_t scriptSettingsPageCount()
    {
        return allPages.size();
    }

    size_t scriptSettingsRevision()
    {
        return revision;
    }

    std::optional<size_t> scriptSettingsPageIndex(size_t id)
    {
        const auto page = std::ranges::find(allPages, id, &PageRegistration::mId);
        if (page == allPages.end())
            return std::nullopt;
        return static_cast<size_t>(page - allPages.begin());
    }

    ScriptSettingsPage scriptSettingsPageAt(size_t index)
    {
        ScriptSettingsPage page;
        const auto& entry = allPages[index];
        const auto& options = entry.mOptions;
        page.mId = entry.mId;
        auto read = [&](lua_State* lua) {
            options.push(lua);
            const int table = lua_gettop(lua);
            page.mName = readString(lua, table, "name");
            page.mSearchHints = readString(lua, table, "searchHints");
            page.mElement = readPageElement(lua, table);
        };
        LuaUtil::Binding::protectedCall(
            options.state(), [](lua_State* lua, void* fn) { (*static_cast<decltype(read)*>(fn))(lua); }, &read);
        if (page.mName.empty())
            Log(Debug::Warning) << "A script settings page has an empty name";
        return page;
    }

    int registerSettingsPage(lua_State* lua)
    {
        if (!lua_istable(lua, 1))
            throw std::runtime_error("Settings page options must be a table");
        allPages.push_back({ nextPageId++, LuaUtil::Binding::RegistryRef(lua, 1) });
        ++revision;
        return 0;
    }

    int removeSettingsPage(lua_State* lua)
    {
        if (!lua_istable(lua, 1))
            throw std::runtime_error("Settings page options must be a table");
        if (std::erase_if(allPages, [lua](const auto& entry) {
                entry.mOptions.push(lua);
                const bool equal = lua_rawequal(lua, 1, -1);
                lua_pop(lua, 1);
                return equal;
            }))
            ++revision;
        return 0;
    }

    void clearSettings()
    {
        if (!allPages.empty())
        {
            allPages.clear();
            ++revision;
        }
    }

    void ensureScriptSettingsPage(size_t index)
    {
        if (index >= allPages.size())
            return;

        const auto& options = allPages[index].mOptions;
        auto ensure = [&](lua_State* lua) {
            options.push(lua);
            const int table = lua_gettop(lua);
            if (readPageElement(lua, table))
                return;
            lua_getfield(lua, table, "layout");
            if (!lua_istable(lua, -1))
                throw std::runtime_error("Settings page layout must be a table");
            auto element = Element::make(lua, -1, true);
            lua_pop(lua, 1);
            element->create();
            pushElement(lua, std::move(element));
            lua_setfield(lua, table, "element");
        };
        LuaUtil::Binding::protectedCall(
            options.state(), [](lua_State* lua, void* fn) { (*static_cast<decltype(ensure)*>(fn))(lua); }, &ensure);
    }

    void attachPageAt(size_t index, LuaAdapter* adapter)
    {
        adapter->detach();
        if (index < allPages.size())
        {
            ensureScriptSettingsPage(index);
            ScriptSettingsPage page = scriptSettingsPageAt(index);
            if (page.mElement.get())
                adapter->attach(page.mElement);
        }
    }
}
