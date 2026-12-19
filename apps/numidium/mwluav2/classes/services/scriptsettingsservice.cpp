#include "scriptsettingsservice.hpp"

#include <MyGUI_ScrollView.h>

#include <components/debug/debuglog.hpp>
#include <components/lua/binding.hpp>
#include <components/lua_ui/adapter.hpp>
#include <components/lua_ui/scriptsettings.hpp>

#include "../../../mwbase/environment.hpp"
#include "../../../mwgui/windowmanagerimp.hpp"

namespace LuaV2
{
    using namespace LuaUtil::Binding;

    namespace
    {
        int getPages(lua_State* state);
        int getRevision(lua_State* state);
        int saveScriptSettings(lua_State*);
    }

    void registerScriptSettingsService(lua_State* lua)
    {
        lua_newtable(lua);
        setFunction<getPages>(lua, "GetPages");
        setFunction<getRevision>(lua, "GetRevision");
        setFunction<saveScriptSettings>(lua, "Save");
        lua_setreadonly(lua, -1, true);
        lua_setfield(lua, -2, "ScriptSettingsService");
    }

    void ScriptSettingsView::attachTo(MyGUI::ScrollView& view)
    {
        mView = &view;
        mAdapter = view.createWidget<LuaUi::LuaAdapter>("", {}, MyGUI::Align::Default);
    }

    void ScriptSettingsView::update(std::optional<std::size_t> page)
    {
        const auto revision = LuaUi::scriptSettingsRevision();
        if (page != mPage || (page && mRevision != revision))
        {
            mRevision = revision;
            mPage = page;
            mAdapter->detach();
            if (page)
            {
                if (const auto index = LuaUi::scriptSettingsPageIndex(*page))
                {
                    try
                    {
                        LuaUi::attachPageAt(*index, mAdapter);
                    }
                    catch (const std::exception& e)
                    {
                        Log(Debug::Error) << "Could not display script settings page: " << e.what();
                    }
                }
            }
            mView->setViewOffset({ 0, 0 });
        }
        if (mView->getCanvasSize() != mAdapter->getSize())
            mView->setCanvasSize(mAdapter->getSize());
    }

    void ScriptSettingsView::clear()
    {
        mView = nullptr;
        mAdapter = nullptr;
        mPage.reset();
    }

    namespace
    {
        int getPages(lua_State* state)
        {
            const auto count = LuaUi::scriptSettingsPageCount();
            lua_createtable(state, static_cast<int>(count), 0);
            for (std::size_t i = 0; i < count; ++i)
            {
                const auto page = LuaUi::scriptSettingsPageAt(i);
                lua_createtable(state, 0, 3);
                lua_pushnumber(state, static_cast<double>(page.mId));
                lua_setfield(state, -2, "Id");
                pushString(state, page.mName);
                lua_setfield(state, -2, "Name");
                pushString(state, page.mSearchHints);
                lua_setfield(state, -2, "SearchHints");
                lua_setreadonly(state, -1, true);
                lua_rawseti(state, -2, static_cast<int>(i + 1));
            }
            lua_setreadonly(state, -1, true);
            return 1;
        }

        int getRevision(lua_State* state)
        {
            lua_pushnumber(state, static_cast<double>(LuaUi::scriptSettingsRevision()));
            return 1;
        }

        int saveScriptSettings(lua_State*)
        {
            static_cast<MWGui::WindowManager&>(*MWBase::Environment::get().getWindowManager()).saveScriptSettings();
            return 0;
        }
    }
}
