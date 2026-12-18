#include "rendertextureservice.hpp"
#include "../viewport.hpp"
#include "../widget.hpp"

namespace LuaV2
{
    using namespace LuaUtil::Binding;
    namespace
    {
        int createViewport(lua_State* lua);
    }

    void registerRenderTextureService(lua_State* lua, const std::shared_ptr<UiRuntime::Screen>& screen)
    {
        registerViewport(lua);
        registerSceneNode(lua);
        lua_newtable(lua);
        pushUserdata(lua, screenType, screen);
        setFunction<createViewport>(lua, "CreateViewport", 1);
        lua_setreadonly(lua, -1, true);
        lua_setfield(lua, -2, "RenderTextureService");
    }

    namespace
    {
        int createViewport(lua_State* lua)
        {
            auto& screen = handle<std::shared_ptr<UiRuntime::Screen>>(lua, lua_upvalueindex(1), screenType);
            auto& images = screen->mViewports;
            std::erase_if(images, [](const auto& image) { return image.expired() || image.lock()->mSize.width == 0; });
            if (images.size() >= 16)
                throw std::runtime_error("Too many active viewports");
            auto viewport = std::make_shared<Viewport>();
            if (!lua_isnoneornil(lua, 2))
                viewport->resize(checkInteger<int>(lua, 2), checkInteger<int>(lua, 3));
            images.push_back(viewport);
            pushViewport(lua, viewport);
            return 1;
        }
    }
}
