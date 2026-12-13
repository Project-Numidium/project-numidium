#include "loadingview.hpp"

#include <MyGUI_RenderManager.h>

#include <components/debug/debuglog.hpp>
#include <components/lua/mathbindings.hpp>
#include <components/vfs/manager.hpp>
#include <components/vfs/recursivedirectoryiterator.hpp>

#include "classes/services/contentservice.hpp"
#include "classes/services/fontservice.hpp"
#include "datatypes/colors.hpp"
#include "enums/enums.hpp"

namespace LuaV2
{
    using namespace LuaUtil::Binding;

    LoadingView::LoadingView(const VFS::Manager& vfs, const std::filesystem::path& resourcePath)
        : mLua(&vfs, nullptr)
        , mUi(&vfs)
    {
        mLua.addInternalLibSearchPath(resourcePath / "lua_libs");
        mLua.protectedStackCall([&](lua_State* lua) {
            LuaUtil::pushMathPackage(lua);
            lua_pop(lua, 1);
            mLua.pushInternalLibResult("loading_screen");
            lua_newtable(lua);
            mUi.pushLoadingUi(lua);
            lua_setfield(lua, -2, "UI");
            registerColors(lua);
            pushEnums(lua);
            lua_setfield(lua, -2, "Enum");
            lua_newtable(lua);
            registerContentService(lua);
            registerFontService(lua);
            lua_setreadonly(lua, -1, true);
            lua_setfield(lua, -2, "Services");
            lua_setreadonly(lua, -1, true);
            lua_newtable(lua);
            int index = 0;
            for (const auto& path : vfs.getRecursiveDirectoryIterator(VFS::Path::NormalizedView("splash/")))
            {
                pushString(lua, path.value());
                lua_rawseti(lua, -2, ++index);
            }
            lua_setreadonly(lua, -1, true);
            call(lua, 2, 1);
            if (!lua_isnil(lua, -1))
                mUpdate = RegistryRef(lua, -1);
        });
    }

    void LoadingView::draw(std::string_view label, double progress, double elapsed, bool centerPanel, bool stretch,
        const std::shared_ptr<MyGUI::ITexture>& background)
    {
        if (!mUpdate)
            return;

        mLua.protectedStackCall([&](lua_State* lua) {
            const auto size = MyGUI::RenderManager::getInstance().getViewSize();
            mUi.setViewportSize(size.width, size.height);
            if (background && !mScene)
            {
                pushUserdata(lua, imageResourceType, ImageResource{ background, size, true });
                mScene = RegistryRef(lua, -1);
                lua_pop(lua, 1);
            }
            mUpdate.push(lua);
            pushString(lua, label);
            lua_pushnumber(lua, progress);
            lua_pushnumber(lua, elapsed);
            lua_pushboolean(lua, centerPanel);
            lua_pushboolean(lua, stretch);
            if (background)
                mScene.push(lua);
            else
                lua_pushnil(lua);
            call(lua, 6, 0);
            mUi.commitLoadingUi(true);
            if (!mVisible)
                Log(Debug::Verbose) << "Showing Luau loading screen with "
                                    << (background ? "a captured scene" : "splash artwork");
            mVisible = true;
        });
    }

    void LoadingView::hide()
    {
        if (!mVisible)
            return;
        mLua.protectedStackCall([&](lua_State* lua) {
            mUpdate.push(lua);
            lua_pushnil(lua);
            call(lua, 1, 0);
            mUi.commitLoadingUi(false);
            mVisible = false;
        });
    }
}
