#include "ui.hpp"

#include "../services/saveservice.hpp"
#include "../services/userinput.hpp"
#include "widget.hpp"

#include <algorithm>
#include <limits>
#include <map>
#include <utility>
#include <variant>

#include <MyGUI_InputManager.h>
#include <MyGUI_LayerManager.h>
#include <MyGUI_RenderManager.h>
#include <MyGUI_Widget.h>

#include <SDL_timer.h>

#include <components/debug/debuglog.hpp>
#include <components/lua/callback.hpp>
#include <components/lua/scriptscontainer.hpp>
#include <components/lua/sharedvalues.hpp>
#include <components/vfs/manager.hpp>

#include "../../mwbase/environment.hpp"
#include "../../mwbase/inputmanager.hpp"
#include "../../mwbase/statemanager.hpp"
#include "../../mwgui/windowmanagerimp.hpp"
#include "../../mwinput/actions.hpp"

namespace LuaV2
{
    using namespace LuaUtil::Binding;
    using Screen = UiRuntime::Screen;

    UiRuntime::Screen::Screen(lua_State* lua, int hiddenData, bool menu, UiRuntime& runtime, const VFS::Manager* vfs)
        : mRuntime(runtime)
        , mRenderer(vfs)
        , mContext(lua, hiddenData, menu, runtime.mSettings)
    {
    }

    void UiRuntime::Screen::addNode(lua_State* lua, WidgetKind kind)
    {
        auto node = std::make_shared<WidgetNode>(kind);
        node->mScreen = weak_from_this();
        pushUserdata(lua, nodeType, node);
        node->mHandle = RegistryRef(lua, -1);
        mNodes.push_back(std::move(node));
    }

    void UiRuntime::Screen::destroy(WidgetNode& node)
    {
        node.mDestroyed = true;
        for (const auto& connection : node.mOwnedConnections)
            if (auto listener = connection.lock())
                *listener = {};
        node.mOwnedConnections.clear();
        for (const auto& [kind, signal] : node.mSignals)
            signal->close();
        while (!node.mChildren.empty())
            destroy(*node.mChildren.back());
        if (node.mParent)
            std::erase(node.mParent->mChildren, &node);
        node.mParent = nullptr;
        node.mHandle = {};
        mRebuild = true;
    }

    void UiRuntime::Screen::close()
    {
        mContext.close();
        mRenderer.clear(mNodes);
        for (const auto& node : mNodes)
            if (!node->mDestroyed)
                destroy(*node);
        mNodes.clear();
    }

    void UiRuntime::Screen::dispatch(lua_State* lua, float dt, bool visible)
    {
        const auto pending = std::exchange(mPendingSignals, {});
        if (visible)
            for (const auto& event : pending)
                event.mSignal->emit(lua, event.mValue);
        mContext.mPreRender->emit(lua, static_cast<double>(dt));
    }

    void UiRuntime::Screen::commit(bool visible)
    {
        if (std::exchange(mRebuild, false))
            mRenderer.clear(mNodes);
        std::erase_if(mNodes, [](const auto& node) { return node->mDestroyed; });
        mRenderer.apply(mNodes, mLayer, visible);
    }

    BindingContext& getBindingContext(UiRuntime::Screen& screen)
    {
        return screen.mContext;
    }

    std::shared_ptr<UiRuntime::Screen> UiRuntime::createScreen(lua_State* lua, bool menu)
    {
        auto screen = std::make_shared<Screen>(lua, 1, menu, *this, mVfs);
        mScreens.push_back(screen);
        return screen;
    }

    void UiRuntime::pushLoadingUi(lua_State* lua)
    {
        registerUiTypes(lua);
        lua_newtable(lua);
        auto screen = std::make_shared<Screen>(lua, -1, false, *this, mVfs);
        lua_pop(lua, 1);
        screen->mLayer = "LoadingScreen";
        mScreens.push_back(screen);
        pushUi(lua, screen);
    }

    void UiRuntime::commitLoadingUi(bool visible)
    {
        mScreens.front()->commit(visible);
    }

    bool UiRuntime::claimTitle(Screen& screen)
    {
        if (screen.mNodes.empty() || screen.mNodes.front()->mChildren.empty() || screen.mRuntime.hasTitle())
            return false;
        screen.mTitle = true;
        Log(Debug::Verbose) << "Lua API v2 title script claimed the title screen";
        return true;
    }

    void UiRuntime::releaseTitle(Screen& screen)
    {
        screen.mTitle = false;
    }

    bool UiRuntime::hasTitle() const
    {
        return std::any_of(mScreens.begin(), mScreens.end(), [](const auto& screen) {
            return screen->mTitle && screen->mContext.valid(screen->mContext.mHiddenData.state());
        });
    }

    class UiRuntime::WidgetInput
    {
    public:
        void initialize(SDL_Window* window) { mWindow = window; }

        void observe(const InputEvent& event)
        {
            using enum InputSignal;
            auto* input = MyGUI::InputManager::getInstancePtr();
            if (!input || !mWindow)
                return;
            switch (event.mSignal)
            {
                case FocusLost:
                    clearHover(event);
                    cancelCaptures(event.mRaw.common.timestamp, true);
                    return;
                case PointerLeft:
                    clearHover(event);
                    return;
                default:
                    break;
            }
            switch (event.mSignal)
            {
                case PointerDown:
                case PointerUp:
                case PointerMove:
                case PointerWheel:
                    pointer(event);
                    return;
                case TouchDown:
                case TouchUp:
                case TouchMove:
                    if (event.mRaw.tfinger.touchId != SDL_MOUSE_TOUCHID)
                        touch(event);
                    return;
                default:
                    break;
            }
            if (auto* node = nodeFor(input->getKeyFocusWidget()); eligible(node) && node->mSelectable)
                switch (event.mSignal)
                {
                    case KeyDown:
                        queue(*node, WidgetSignal::KeyDown, event);
                        break;
                    case KeyUp:
                        queue(*node, WidgetSignal::KeyUp, event);
                        break;
                    case KeyRepeated:
                        queue(*node, WidgetSignal::KeyRepeated, event);
                        break;
                    case TextInput:
                        queue(*node, WidgetSignal::TextInput, event);
                        break;
                    case CompositionChanged:
                        queue(*node, WidgetSignal::CompositionChanged, event);
                        break;
                    case GamepadButtonDown:
                        queue(*node, WidgetSignal::GamepadButtonDown, event);
                        break;
                    case GamepadButtonUp:
                        queue(*node, WidgetSignal::GamepadButtonUp, event);
                        break;
                    case GamepadAxisChanged:
                        queue(*node, WidgetSignal::GamepadAxisChanged, event);
                        break;
                    default:
                        break;
                }
        }

        void refresh()
        {
            if (!mPointerCaptures.empty() || !mTouchCaptures.empty())
                cancelCaptures(SDL_GetTicks(), false);
            if (mLastPointer)
            {
                const auto point = pointerPosition(*mLastPointer);
                hover(*mLastPointer, point, hit(point));
            }
        }

        CursorHandle cursor() const
        {
            // A captured drag keeps the cursor from the widget that received the press.
            for (const auto& [key, capture] : mPointerCaptures)
            {
                if (mLastPointer && key.first != mLastPointer->mDeviceId)
                    continue;
                if (const auto pressed = capture.mTarget.lock(); eligible(pressed.get()))
                    return cursorFor(pressed.get());
            }
            return mLastPointer ? cursorFor(hit(pointerPosition(*mLastPointer))) : CursorHandle{};
        }

    private:
        struct Capture
        {
            std::weak_ptr<WidgetNode> mTarget;
            InputEvent mPress;
            MyGUI::FloatPoint mStart;
            bool mTap = true;
        };

        static WidgetNode* nodeFor(MyGUI::Widget* widget)
        {
            for (; widget; widget = widget->getParent())
                if (auto* node = widget->getUserData<WidgetNode*>(false))
                    return *node;
            return nullptr;
        }

        static bool displayed(const WidgetNode* node)
        {
            return node && !node->mDestroyed && node->mWidget && node->mWidget->getInheritedVisible()
                && node->mWidget->getInheritedEnabled();
        }

        static bool eligible(const WidgetNode* node)
        {
            return displayed(node) && !MyGUI::InputManager::getInstance().isModalAny();
        }

        static CursorHandle cursorFor(const WidgetNode* node)
        {
            for (; node; node = node->mParent)
                if (node->mCursor)
                    return node->mCursor;
            return {};
        }

        static WidgetNode* hit(MyGUI::FloatPoint point)
        {
            if (MyGUI::InputManager::getInstance().isModalAny())
                return nullptr;
            auto* node = nodeFor(MyGUI::LayerManager::getInstance().getWidgetFromPoint(
                static_cast<int>(std::floor(point.left)), static_cast<int>(std::floor(point.top))));
            return displayed(node) ? node : nullptr;
        }

        MyGUI::FloatPoint pointerPosition(const InputEvent& event) const
        {
            const auto& raw = event.mRaw;
            MyGUI::IntPoint position;
            if (event.mSignal == InputSignal::PointerMove)
                position.set(raw.motion.x, raw.motion.y);
            else if (event.mSignal == InputSignal::PointerWheel)
                position.set(raw.wheel.mouseX, raw.wheel.mouseY);
            else
                position.set(raw.button.x, raw.button.y);
            int width, height;
            SDL_GetWindowSize(mWindow, &width, &height);
            const auto size = MyGUI::RenderManager::getInstance().getViewSize();
            return { static_cast<float>(position.left) * size.width / std::max(width, 1),
                static_cast<float>(position.top) * size.height / std::max(height, 1) };
        }

        static void queue(
            WidgetNode& node, WidgetSignal kind, const InputEvent& event, std::optional<MyGUI::FloatPoint> point = {})
        {
            if (event.mPhase == InputSignal::InputBegan)
                node.queueInput(WidgetSignal::InputBegan, event, point);
            else if (event.mPhase == InputSignal::InputChanged)
                node.queueInput(WidgetSignal::InputChanged, event, point);
            else if (event.mPhase == InputSignal::InputEnded)
                node.queueInput(WidgetSignal::InputEnded, event, point);
            node.queueInput(kind, event, point);
        }

        void clearHover(const InputEvent& event)
        {
            const auto point = mLastPointer ? std::optional{ pointerPosition(*mLastPointer) } : std::nullopt;
            for (const auto& previous : mHovered)
                if (const auto node = previous.lock())
                    node->queueInput(WidgetSignal::PointerLeave, event, point);
            mHovered.clear();
            mLastPointer.reset();
        }

        void hover(const InputEvent& event, MyGUI::FloatPoint point, WidgetNode* target)
        {
            std::vector<std::weak_ptr<WidgetNode>> next;
            for (auto* node = target; node; node = node->mParent)
                next.push_back(node->weak_from_this());
            const auto contains = [](const auto& list, const auto& node) {
                return std::any_of(list.begin(), list.end(), [&](const auto& item) { return item.lock() == node; });
            };
            for (const auto& previous : mHovered)
                if (const auto node = previous.lock(); node && !contains(next, node))
                    node->queueInput(WidgetSignal::PointerLeave, event, point);
            for (auto iter = next.rbegin(); iter != next.rend(); ++iter)
                if (const auto node = iter->lock(); node && !contains(mHovered, node))
                    node->queueInput(WidgetSignal::PointerEnter, event, point);
            mHovered = std::move(next);
        }

        void cancelCaptures(Uint32 timestamp, bool all)
        {
            const auto cancel = [&](auto& captures) {
                for (auto& [key, capture] : captures)
                    if (const auto node = capture.mTarget.lock(); node && (all || !eligible(node.get())))
                    {
                        auto event = capture.mPress;
                        event.mRaw.common.timestamp = timestamp;
                        node->queueInput(WidgetSignal::InputCancelled, event);
                        capture.mTarget.reset();
                    }
                if (all)
                    captures.clear();
            };
            cancel(mPointerCaptures);
            cancel(mTouchCaptures);
        }

        void pointer(const InputEvent& event)
        {
            const auto& raw = event.mRaw;
            const auto point = pointerPosition(event);
            auto* target = hit(point);
            // Native touch events already carry the contact. Do not deliver SDL's duplicate mouse events.
            if (event.mDeviceId == SDL_TOUCH_MOUSEID)
                return;
            mLastPointer = event;
            hover(event, point, target);
            cancelCaptures(event.mRaw.common.timestamp, false);
            switch (event.mSignal)
            {
                case InputSignal::PointerDown:
                    if (target)
                    {
                        mPointerCaptures.insert_or_assign(
                            { event.mDeviceId, raw.button.button }, Capture{ target->weak_from_this(), event, point });
                        queue(*target, WidgetSignal::PointerDown, event, point);
                    }
                    break;
                case InputSignal::PointerUp:
                {
                    auto capture = mPointerCaptures.extract({ event.mDeviceId, raw.button.button });
                    const auto pressed
                        = capture.empty() ? std::shared_ptr<WidgetNode>{} : capture.mapped().mTarget.lock();
                    if (eligible(pressed.get()))
                        queue(*pressed, WidgetSignal::PointerUp, event, point);
                    else if (capture.empty() && target)
                        queue(*target, WidgetSignal::PointerUp, event, point);
                    break;
                }
                case InputSignal::PointerMove:
                {
                    std::vector<WidgetNode*> delivered;
                    for (const auto& [key, capture] : mPointerCaptures)
                        if (const auto pressed = capture.mTarget.lock(); key.first == event.mDeviceId && pressed
                            && std::find(delivered.begin(), delivered.end(), pressed.get()) == delivered.end())
                        {
                            queue(*pressed, WidgetSignal::PointerMove, event, point);
                            delivered.push_back(pressed.get());
                        }
                    if (delivered.empty() && target)
                        queue(*target, WidgetSignal::PointerMove, event, point);
                    break;
                }
                case InputSignal::PointerWheel:
                    if (target)
                    {
                        queue(*target, WidgetSignal::PointerWheel, event, point);
                        // Let a scroll container handle wheel events over children that do not handle them.
                        for (auto* node = target; node; node = node->mParent)
                        {
                            const auto listener = node->mSignals.find(WidgetSignal::PointerWheel);
                            if (listener == node->mSignals.end() || !listener->second->connected())
                                continue;
                            if (node != target)
                                node->queueInput(WidgetSignal::PointerWheel, event, point);
                            break;
                        }
                        const float scroll
                            = raw.wheel.preciseY * (raw.wheel.direction == SDL_MOUSEWHEEL_FLIPPED ? -1.f : 1.f);
                        if (scroll != 0)
                            target->queueInput(
                                scroll > 0 ? WidgetSignal::PointerWheelForward : WidgetSignal::PointerWheelBackward,
                                event, point);
                    }
                    break;
                default:
                    break;
            }
        }

        void touch(const InputEvent& event)
        {
            const auto& finger = event.mRaw.tfinger;
            const auto key = std::pair{ finger.touchId, finger.fingerId };
            const auto size = MyGUI::RenderManager::getInstance().getViewSize();
            const MyGUI::FloatPoint point(finger.x * size.width, finger.y * size.height);
            cancelCaptures(event.mRaw.common.timestamp, false);
            if (event.mSignal == InputSignal::TouchDown)
            {
                if (auto* target = hit(point))
                {
                    mTouchCaptures.insert_or_assign(key, Capture{ target->weak_from_this(), event, point });
                    queue(*target, WidgetSignal::TouchDown, event, point);
                }
                return;
            }
            const auto capture = mTouchCaptures.find(key);
            if (capture == mTouchCaptures.end())
                return;
            auto& press = capture->second;
            if (const auto node = press.mTarget.lock())
            {
                const auto delta = point - press.mStart;
                const bool tap = press.mTap && delta.left * delta.left + delta.top * delta.top <= 64.f;
                if (event.mSignal == InputSignal::TouchMove)
                {
                    press.mTap = tap;
                    queue(*node, WidgetSignal::TouchMove, event, point);
                }
                else
                {
                    queue(*node, WidgetSignal::TouchUp, event, point);
                    if (tap && finger.timestamp - press.mPress.mRaw.tfinger.timestamp <= 350
                        && hit(point) == node.get())
                        node->queueInput(WidgetSignal::TouchTap, event, point);
                }
            }
            if (event.mSignal == InputSignal::TouchUp)
                mTouchCaptures.erase(capture);
        }

        SDL_Window* mWindow = nullptr;
        std::optional<InputEvent> mLastPointer;
        std::vector<std::weak_ptr<WidgetNode>> mHovered;
        std::map<std::pair<std::int64_t, Uint8>, Capture> mPointerCaptures;
        std::map<std::pair<SDL_TouchID, SDL_FingerID>, Capture> mTouchCaptures;
    };

    UiRuntime::UiRuntime(const VFS::Manager* vfs)
        : mVfs(vfs)
        , mUserInput(std::make_unique<UserInput>())
        , mWidgetInput(std::make_unique<WidgetInput>())
        , mCursors(std::make_unique<CursorService>(vfs))
    {
    }

    void UiRuntime::initializeInput(SDL_Window* window)
    {
        mUserInput->initialize(window);
        mWidgetInput->initialize(window);
    }

    void UiRuntime::observeInput(const SDL_Event& event)
    {
        auto& bindings = *MWBase::Environment::get().getInputManager();
        const bool capturing = bindings.isRebinding();
        bool capturedKey = false;
        if (event.type == SDL_KEYDOWN)
        {
            if (capturing)
                mRebindKeys.insert(event.key.keysym.scancode);
            else if (!event.key.repeat)
                mRebindKeys.erase(event.key.keysym.scancode);
            capturedKey = mRebindKeys.contains(event.key.keysym.scancode);
            mSuppressRebindText = capturedKey;
        }
        else if (event.type == SDL_KEYUP)
            capturedKey = mRebindKeys.erase(event.key.keysym.scancode) != 0;
        const bool capturedText = mSuppressRebindText
            && (event.type == SDL_TEXTINPUT || event.type == SDL_TEXTEDITING || event.type == SDL_TEXTEDITING_EXT);
        const auto* input = mUserInput->observe(event, capturedKey || capturedText || capturing);
        if (!input)
            return;
        if (input->mSignal == InputSignal::FocusLost || input->mSignal == InputSignal::GamepadDisconnected)
        {
            if (input->mSignal == InputSignal::FocusLost)
            {
                mRebindKeys.clear();
                mSuppressRebindText = false;
            }
            if (capturing)
                bindings.cancelRebind();
            mWidgetInput->observe(*input);
        }
        else if (!input->mConsumed)
            mWidgetInput->observe(*input);
    }

    void UiRuntime::dispatchInput(lua_State* lua, bool mainMenu)
    {
        auto events = mUserInput->takeEvents();
        if (events.empty())
            return;
        auto screens = mScreens;
        std::erase_if(screens,
            [&](const auto& screen) { return (!screen->mContext.mMenu && mainMenu) || !screen->mContext.valid(lua); });
        for (auto& event : events)
        {
            const auto changed = mUserInput->apply(event);
            if (!changed
                || (event.mConsumed && event.mSignal != InputSignal::FocusLost
                    && event.mSignal != InputSignal::GamepadDisconnected))
                continue;
            for (const auto& screen : screens)
            {
                const auto emit = [&](InputSignal signal, EventArgument argument) {
                    const auto& listeners = screen->mContext.mInputSignals[static_cast<std::size_t>(signal)];
                    if (listeners)
                        listeners->emit(lua, argument);
                };
                if (*changed)
                    emit(InputSignal::LastInputDeviceChanged, mUserInput.get());
                if (event.mPhase)
                    emit(*event.mPhase, &event);
                emit(event.mSignal, &event);
            }
        }
    }

    void UiRuntime::menuStateChanged(lua_State* lua)
    {
        const auto screens = mScreens;
        for (const auto& screen : screens)
            if (screen->mContext.mMenu && screen->mContext.valid(lua))
                screen->mContext.mStateChanged->emit(lua);
    }

    void UiRuntime::setViewportSize(int width, int height)
    {
        if (mViewportWidth == width && mViewportHeight == height)
            return;
        mViewportWidth = width;
        mViewportHeight = height;
        for (const auto& screen : mScreens)
            screen->mNodes.front()->mViewport = { width, height };
    }

    void UiRuntime::preRender(lua_State* lua, float dt, bool mainMenu)
    {
        const auto size = MyGUI::RenderManager::getInstance().getViewSize();
        setViewportSize(size.width, size.height);
        std::erase_if(mScreens, [&](const auto& screen) {
            if (screen->mContext.valid(lua))
                return false;
            screen->close();
            return true;
        });
        const bool title
            = MWBase::Environment::get().getStateManager()->getState() == MWBase::StateManager::State_NoGame;
        const auto screens = mScreens;
        const bool optionsRequested = std::exchange(mOptionsRequested, false);
        const bool loadRequested = std::exchange(mLoadRequested, false);
        const bool saveRequested = std::exchange(mSaveRequested, false);
        if ((optionsRequested || loadRequested || saveRequested) && mainMenu && !title)
            for (const auto& screen : screens)
            {
                const auto& context = screen->mContext;
                const auto& signal = saveRequested ? context.mSaveRequested
                    : loadRequested                ? context.mLoadRequested
                                                   : context.mOptionsRequested;
                if (signal)
                    signal->emit(lua);
            }
        mWidgetInput->refresh();
        for (const auto& screen : screens)
        {
            dispatchSaveCompletion(lua, screen->mContext);
            screen->dispatch(lua, dt, screen->mContext.mMenu == mainMenu && (!screen->mTitle || title));
        }
        mSettings.apply();
        for (const auto& screen : screens)
        {
            screen->mContext.dispatchSettingChanges(lua);
            if (screen->mContext.mMenu && (!mainMenu || (screen->mTitle && !title)))
                screen->mContext.cancelRebind();
            screen->mContext.dispatchBindingChanges(lua);
        }
        auto& windows = static_cast<MWGui::WindowManager&>(*MWBase::Environment::get().getWindowManager());
        const bool menuOverlayOpen = mainMenu && std::ranges::any_of(screens, [&](const auto& screen) {
            return screen->mContext.mMenuOverlayOpen && (!screen->mTitle || title);
        });
        windows.setMenuOverlayOpen(menuOverlayOpen);
        for (const auto& screen : screens)
        {
            if (screen->mTitle && !title)
                screen->mRenderer.clear(screen->mNodes);
            else
                screen->commit(screen->mContext.mMenu == mainMenu);
        }
        mCursors->update(mWidgetInput->cursor());
    }

    void UiRuntime::clear()
    {
        for (const auto& screen : mScreens)
            screen->close();
        mScreens.clear();
        mOptionsRequested = false;
        mLoadRequested = false;
        mSaveRequested = false;
        mCursors->clear();
    }

    UiRuntime::~UiRuntime()
    {
        clear();
    }
}
