#ifndef OPENMW_MWLUAV2_LOADINGVIEW_HPP
#define OPENMW_MWLUAV2_LOADINGVIEW_HPP

#include <filesystem>
#include <string_view>

#include <components/lua/luastate.hpp>

#include "datatypes/imageresource.hpp"
#include "objects/ui.hpp"

namespace LuaV2
{
    class LoadingView
    {
    public:
        LoadingView(const VFS::Manager& vfs, const std::filesystem::path& resourcePath);
        void draw(std::string_view label, double progress, double elapsed, bool centerPanel, bool stretch,
            const std::shared_ptr<MyGUI::ITexture>& background);
        void hide();

    private:
        LuaUtil::LuaState mLua;
        UiRuntime mUi;
        LuaUtil::Binding::RegistryRef mUpdate;
        LuaUtil::Binding::RegistryRef mScene;
        bool mVisible = false;
    };
}

#endif
