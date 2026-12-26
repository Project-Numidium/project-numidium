#ifndef NUMIDIUM_MWLUAV2_UISERVICE_HPP
#define NUMIDIUM_MWLUAV2_UISERVICE_HPP

#include "../ui.hpp"

namespace LuaV2
{
    struct WidgetNode;
    struct InputCapture;

    class UiService
    {
    public:
        using Screen = UiRuntime::Screen;
        void registerService(lua_State* lua, const std::shared_ptr<Screen>& screen, UiRuntime& runtime);
        void update();
        void restoreFocus();
        void endWorld();
        void clear();
        bool pauseRequested() const;
        bool acceptsInput(const Screen& screen) const;
        bool acceptsInput(const WidgetNode& node) const;
        bool hasCapture(const Screen& screen) const;
        WidgetNode* modalRoot() const;

    private:
        static int captureInput(lua_State* lua);
        static int getFocusedWidget(lua_State* lua);
        static int isInputCaptured(lua_State* lua);
        void prune();
        std::vector<std::shared_ptr<InputCapture>> mStack;
        std::shared_ptr<InputCapture> mActive;
        std::weak_ptr<WidgetNode> mRestore;
        bool mSuspended = false;
    };
}

#endif
