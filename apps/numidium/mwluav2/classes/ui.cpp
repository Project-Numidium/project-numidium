#include "services/playercontrolservice.hpp"
#include "ui.hpp"

#include "services/saveservice.hpp"
#include "services/uiservice.hpp"
#include "services/userinput.hpp"
#include "widget.hpp"
#include "widgetclicks.hpp"

#include <algorithm>
#include <limits>
#include <map>
#include <stdexcept>
#include <utility>
#include <variant>

#include <MyGUI_InputManager.h>
#include <MyGUI_LayerManager.h>
#include <MyGUI_RenderManager.h>
#include <MyGUI_Widget.h>

#include <SDL3/SDL_timer.h>

#include <components/debug/debuglog.hpp>
#include <components/lua/sharedvalues.hpp>
#include <components/luav2/runtime.hpp>
#include <components/luav2/signal.hpp>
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

    UiRuntime::Screen::Screen(bool application, UiRuntime& runtime, const VFS::Manager* vfs)
        : mRuntime(runtime)
        , mRenderer(vfs)
        , mContext(application, runtime.mSettings)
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
        mHierarchyChanged |= node.mWidget != nullptr;
    }

    void UiRuntime::Screen::clearViewports()
    {
        for (auto& weak : mViewports)
            if (auto image = weak.lock())
                image->destroy();
        mViewports.clear();
    }

    void UiRuntime::Screen::close()
    {
        clearViewports();
        if (mNotification)
            mNotification->close();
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
        // Input capture suppresses widget events, but gameplay notices still need delivery.
        for (const auto& event : pending)
            if (visible || event.mSignal == mNotification)
                event.mSignal->emit(lua, event.mValue);
        for (auto& weak : mViewports)
            if (auto image = weak.lock())
                image->tick(dt);
        mContext.mPreRender->emit(lua, static_cast<double>(dt));
    }

    void UiRuntime::Screen::selectLayer(UiLayer layer)
    {
        const auto& root = *mNodes.front();
        if (mLayer != UiLayer::Standard || root.mWidget || !root.mChildren.empty())
            throw std::logic_error("Select a UI layer once before mounting widgets on UI.Root");
        mLayer = layer;
    }

    void UiRuntime::Screen::commit(bool visible)
    {
        // Move surviving children before retiring their old native parents.
        mRenderer.apply(mNodes, mLayer, visible);
        if (std::exchange(mHierarchyChanged, false))
            mRenderer.prune(mNodes);
        std::erase_if(mNodes, [](const auto& node) { return node->mDestroyed; });
    }

    BindingContext& getBindingContext(UiRuntime::Screen& screen)
    {
        return screen.mContext;
    }

    std::shared_ptr<UiRuntime::Screen> UiRuntime::createScreen(bool application)
    {
        auto screen = std::make_shared<Screen>(application, *this, mVfs);
        mScreens.push_back(screen);
        return screen;
    }

    class UiRuntime::WidgetInput
    {
    public:
        explicit WidgetInput(const UiService& service)
            : mService(service)
        {
        }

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
                    if (event.mRaw.tfinger.touchID != SDL_MOUSE_TOUCHID)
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
            if (mLastPointer && pointerLocked())
            {
                clearHover(*mLastPointer);
                mLastPointer.reset();
                cancelCaptures(SDL_GetTicksNS(), true);
                return;
            }
            if (!mPointerCaptures.empty() || !mTouchCaptures.empty())
                cancelCaptures(SDL_GetTicksNS(), false);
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

        bool eligible(const WidgetNode* node) const
        {
            return displayed(node) && mService.acceptsInput(*node) && !MyGUI::InputManager::getInstance().isModalAny();
        }

        static CursorHandle cursorFor(const WidgetNode* node)
        {
            for (; node; node = node->mParent)
                if (node->mCursor)
                    return node->mCursor;
            return {};
        }

        WidgetNode* hit(MyGUI::FloatPoint point) const
        {
            auto* node = nodeFor(MyGUI::LayerManager::getInstance().getWidgetFromPoint(
                static_cast<int>(std::floor(point.left)), static_cast<int>(std::floor(point.top))));
            return eligible(node) ? node : nullptr;
        }

        MyGUI::FloatPoint pointerPosition(const InputEvent& event) const
        {
            const auto& raw = event.mRaw;
            MyGUI::FloatPoint position;
            if (event.mSignal == InputSignal::PointerMove)
                position.set(raw.motion.x, raw.motion.y);
            else if (event.mSignal == InputSignal::PointerWheel)
                position.set(raw.wheel.mouse_x, raw.wheel.mouse_y);
            else
                position.set(raw.button.x, raw.button.y);
            int width, height;
            SDL_GetWindowSize(mWindow, &width, &height);
            const auto size = MyGUI::RenderManager::getInstance().getViewSize();
            return { position.left * size.width / std::max(width, 1),
                position.top * size.height / std::max(height, 1) };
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
            for (auto* node = target; node && mService.acceptsInput(*node); node = node->mParent)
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

        void cancelCaptures(Uint64 timestamp, bool all)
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
            if (all)
                mClicks = {};
        }

        static bool pointerLocked()
        {
            const auto& env = MWBase::Environment::get();
            return env.getWindowManager()->isUiInputCaptured()
                && env.getInputManager()->getCursorMode() == MWBase::CursorMode::Locked;
        }

        void pointer(const InputEvent& input)
        {
            // Native touch events already carry the contact. Do not deliver SDL's duplicate mouse events.
            if (pointerLocked() || input.mDeviceId == SDL_TOUCH_MOUSEID)
                return;
            // Only widget events use target-relative counts. UserInputService keeps SDL's raw counts.
            mLastPointer = input;
            auto& event = *mLastPointer;
            auto& raw = event.mRaw;
            const auto point = pointerPosition(event);
            auto* target = hit(point);
            auto release = mPointerCaptures.end();
            if (event.mSignal == InputSignal::PointerDown)
                raw.button.clicks = mClicks.press(raw.button, target);
            else if (event.mSignal == InputSignal::PointerUp)
            {
                release = mPointerCaptures.find({ event.mDeviceId, raw.button.button });
                raw.button.clicks = release == mPointerCaptures.end() ? 0 : release->second.mPress.mRaw.button.clicks;
            }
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
                    if (release == mPointerCaptures.end())
                    {
                        if (target)
                            queue(*target, WidgetSignal::PointerUp, event, point);
                        break;
                    }
                    if (const auto pressed = release->second.mTarget.lock(); eligible(pressed.get()))
                    {
                        if (pressed.get() == target)
                            mClicks.complete(release->second.mPress.mRaw.button, pressed);
                        queue(*pressed, WidgetSignal::PointerUp, event, point);
                    }
                    mPointerCaptures.erase(release);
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
                        for (auto* node = target; node && mService.acceptsInput(*node); node = node->mParent)
                        {
                            const auto listener = node->mSignals.find(WidgetSignal::PointerWheel);
                            if (listener == node->mSignals.end() || !listener->second->connected())
                                continue;
                            if (node != target)
                                node->queueInput(WidgetSignal::PointerWheel, event, point);
                            break;
                        }
                        const float scroll
                            = raw.wheel.y * (raw.wheel.direction == SDL_MOUSEWHEEL_FLIPPED ? -1.f : 1.f);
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
            const auto key = std::pair{ finger.touchID, finger.fingerID };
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
                    if (tap && finger.timestamp - press.mPress.mRaw.tfinger.timestamp <= SDL_MS_TO_NS(350)
                        && hit(point) == node.get())
                        node->queueInput(WidgetSignal::TouchTap, event, point);
                }
            }
            if (event.mSignal == InputSignal::TouchUp)
                mTouchCaptures.erase(capture);
        }

        const UiService& mService;
        SDL_Window* mWindow = nullptr;
        std::optional<InputEvent> mLastPointer;
        WidgetClicks<WidgetNode> mClicks;
        std::vector<std::weak_ptr<WidgetNode>> mHovered;
        std::map<std::pair<std::int64_t, Uint8>, Capture> mPointerCaptures;
        std::map<std::pair<SDL_TouchID, SDL_FingerID>, Capture> mTouchCaptures;
    };

    UiRuntime::UiRuntime(const VFS::Manager* vfs)
        : mVfs(vfs)
        , mUserInput(std::make_unique<UserInput>())
        , mUiService(std::make_unique<UiService>())
        , mWidgetInput(std::make_unique<WidgetInput>(*mUiService))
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
        if (event.type == SDL_EVENT_KEY_DOWN)
        {
            if (capturing)
                mRebindKeys.insert(event.key.scancode);
            else if (!event.key.repeat)
                mRebindKeys.erase(event.key.scancode);
            capturedKey = mRebindKeys.contains(event.key.scancode);
            mSuppressRebindText = capturedKey;
        }
        else if (event.type == SDL_EVENT_KEY_UP)
            capturedKey = mRebindKeys.erase(event.key.scancode) != 0;
        const bool capturedText = mSuppressRebindText
            && (event.type == SDL_EVENT_TEXT_INPUT || event.type == SDL_EVENT_TEXT_EDITING);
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

    void UiRuntime::dispatchInput(lua_State* lua, bool loadingOnly)
    {
        auto events = mUserInput->takeEvents();
        if (mActions && (loadingOnly || mUiService->modalRoot()))
            mActions->releaseActions();
        if (events.empty())
            return;
        auto screens = mScreens;
        std::erase_if(screens, [&](const auto& screen) { return (screen->mLayer == UiLayer::Loading) != loadingOnly; });
        for (auto& event : events)
        {
            const auto previous = mUserInput->preferredInput();
            const auto changed = mUserInput->apply(event);
            if (mActions && !mActions->mProfile.empty() && !loadingOnly)
            {
                const auto& raw = event.mRaw;
                if (event.mConsumed || mUiService->modalRoot() || event.mSignal == InputSignal::FocusLost
                    || event.mSignal == InputSignal::GamepadDisconnected)
                    mActions->releaseActions();
                else if (raw.type == SDL_EVENT_KEY_DOWN || raw.type == SDL_EVENT_KEY_UP)
                {
                    if (!raw.key.repeat)
                        mActions->observeAction(std::string("Key:") + SDL_GetScancodeName(raw.key.scancode), raw.key.down);
                }
                else if (raw.type == SDL_EVENT_MOUSE_BUTTON_DOWN || raw.type == SDL_EVENT_MOUSE_BUTTON_UP)
                    mActions->observeAction("Mouse:" + std::to_string(raw.button.button), raw.button.down);
                else if (raw.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN || raw.type == SDL_EVENT_GAMEPAD_BUTTON_UP)
                {
                    if (const auto* name = SDL_GetGamepadStringForButton(static_cast<SDL_GamepadButton>(raw.gbutton.button)))
                        mActions->observeAction(std::string("Button:") + name, raw.gbutton.down);
                }
                else if (raw.type == SDL_EVENT_GAMEPAD_AXIS_MOTION)
                {
                    if (const auto* name = SDL_GetGamepadStringForAxis(static_cast<SDL_GamepadAxis>(raw.gaxis.axis)))
                        mActions->observeAction(std::string("Axis:") + name, controllerAxisValue(raw.gaxis) > .5);
                }
            }
            // Reserved, non-repeating application shortcuts remain available during
            // a modal capture. Ordinary input stays confined to the focused scope.
            if (event.isReservedPress())
                for (const auto& screen : screens)
                    if (const auto& signal
                        = screen->mContext.mInputSignals[static_cast<size_t>(InputSignal::ReservedKeyDown)])
                        signal->emit(lua, &event);
            if (!changed
                || (event.mConsumed && event.mSignal != InputSignal::FocusLost
                    && event.mSignal != InputSignal::GamepadDisconnected))
                continue;
            for (const auto& screen : screens)
            {
                if (!mUiService->acceptsInput(*screen) && event.mSignal != InputSignal::FocusLost
                    && event.mSignal != InputSignal::GamepadDisconnected)
                    continue;
                const auto emit = [&](InputSignal signal, EventArgument argument) {
                    const auto& listeners = screen->mContext.mInputSignals[static_cast<std::size_t>(signal)];
                    if (listeners)
                        listeners->emit(lua, argument);
                };
                if (*changed)
                    emit(InputSignal::LastInputDeviceChanged, mUserInput.get());
                if (previous != mUserInput->preferredInput())
                    emit(InputSignal::PreferredInputChanged, mUserInput->preferredInput());
                if (event.mPhase)
                    emit(*event.mPhase, &event);
                emit(event.mSignal, &event);
            }
        }
    }

    bool UiRuntime::queueNotification(const std::string& text)
    {
        bool queued = false;
        for (const auto& screen : mScreens)
        {
            if (screen->mNotification && screen->mNotification->connected())
            {
                screen->mPendingSignals.push_back({ screen->mNotification, text });
                queued = true;
            }
        }
        return queued;
    }

    void UiRuntime::dispatchLifecycleEvents(lua_State* lua)
    {
        const bool changed = std::exchange(mStateChanged, false);
        const bool death = std::exchange(mPlayerDeathFinished, false);
        const bool blocked = std::exchange(mNativeCloseBlocked, false);
        if (!changed && !death && !blocked)
            return;

        const auto screens = mScreens;
        for (const auto& screen : screens)
        {
            auto& context = screen->mContext;
            if (!context.mApplication)
                continue;
            if (changed)
                context.mStateChanged->emit(lua);
            if (death && context.mPlayerDeathFinished)
                context.mPlayerDeathFinished->emit(lua);
            if (blocked && context.mNativeCloseBlocked)
                context.mNativeCloseBlocked->emit(lua);
        }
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

    void UiRuntime::preRender(lua_State* lua, float dt)
    {
        const auto size = MyGUI::RenderManager::getInstance().getViewSize();
        setViewportSize(size.width, size.height);
        dispatchLifecycleEvents(lua);
        const auto screens = mScreens;
        mWidgetInput->refresh();
        for (const auto& screen : screens)
        {
            dispatchSaveCompletion(lua, screen->mContext);
            screen->dispatch(lua, dt, mUiService->acceptsInput(*screen));
        }
        mSettings.apply();
        for (const auto& screen : screens)
        {
            screen->mContext.dispatchSettingChanges(lua);
            screen->mContext.dispatchBindingChanges(lua);
        }
        mUiService->update();
        for (const auto& screen : screens)
        {
            if (screen->mLayer == UiLayer::Loading)
                continue;
            screen->mRenderer.setModalRoot(mUiService->modalRoot());
            screen->commit(true);
        }
        mUiService->restoreFocus();
        mCursors->update(mWidgetInput->cursor());
    }

    bool UiRuntime::pauseRequested() const
    {
        return mUiService->pauseRequested();
    }

    void UiRuntime::endWorld()
    {
        mUiService->endWorld();
        mMultiplayer = false;
        mOpenContainer = {};
        mInventoryEnabled = false;
        mDialoguesEnabled = false;
        mInventoryRequested = false;
        mWorldInput.reset();
        mWorldScope.reset();
        std::erase_if(mScreens, [](const auto& screen) {
            if (!screen->mContext.mApplication)
            {
                screen->close();
                return true;
            }
            screen->clearViewports();
            return false;
        });
    }

    void UiRuntime::clear()
    {
        mWorldScope.reset();
        mUiService->clear();
        for (const auto& screen : mScreens)
            screen->close();
        mScreens.clear();
        mCursors->clear();
    }

    UiRuntime::~UiRuntime()
    {
        clear();
    }
}
