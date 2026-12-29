#ifndef MWINPUT_MWINPUTMANAGERIMP_H
#define MWINPUT_MWINPUTMANAGERIMP_H

#include <components/misc/vector.hpp>
#include <functional>
#include <memory>

#include <components/sdlutil/events.hpp>
#include <components/settings/settings.hpp>
#include <filesystem>

#include "../mwbase/inputmanager.hpp"

#include "actions.hpp"

#include <vector>

namespace MWWorld
{
    class Player;
}

namespace MWBase
{
    class WindowManager;
}

namespace SDLUtil
{
    class InputWrapper;
}

struct SDL_Window;

namespace MWInput
{
    class ControlSwitch;
    class ActionManager;
    class BindingsManager;
    class ControllerManager;
    class KeyboardManager;
    class MouseManager;
    class SensorManager;
    class GyroManager;

    /**
     * @brief Class that provides a high-level API for game input
     */
    class InputManager final : public MWBase::InputManager
    {
    public:
        InputManager(SDL_Window* window, std::unique_ptr<SDLUtil::InputWrapper> inputWrapper,
            std::function<void()> takeScreenshot, const std::filesystem::path& userFile, bool userFileExists,
            const std::filesystem::path& userControllerBindingsFile,
            const std::filesystem::path& controllerBindingsFile);

        ~InputManager() final;

        /// Clear all savegame-specific data
        void clear() override;

        void update(float dt, bool disableControls, bool disableEvents = false) override;

        void changeInputMode(bool guiMode) override;

        void setCursorMode(MWBase::CursorMode mode) override;
        MWBase::CursorMode getCursorMode() const override;
        void setCursorPosition(const Misc::Vec2f& position) override;
        Misc::Vec2f getCursorPosition() const override;

        void processChangedSettings(const Settings::CategorySettingVector& changed) override;

        void setDragDrop(bool dragDrop) override;
        void setGamepadGuiCursorEnabled(bool enabled) override;
        bool isGamepadGuiCursorEnabled() override;

        void toggleControlSwitch(std::string_view sw, bool value) override;
        bool getControlSwitch(std::string_view sw) override;

        std::string_view getActionDescription(int action) const override;
        std::string getActionKeyBindingName(int action) const override;
        std::string getActionControllerBindingName(int action) const override;
        bool actionIsActive(int action) const override;

        float getActionValue(int action) const override;
        bool isControllerButtonPressed(SDL_GamepadButton button) const override;
        float getControllerAxisValue(SDL_GamepadAxis axis) const override;
        int getMouseMoveX() const override;
        int getMouseMoveY() const override;
        void warpMouseToWidget(MyGUI::Widget* widget) override;

        int getNumActions() override { return A_Last; }
        const std::initializer_list<int>& getActionKeySorting() override;
        const std::initializer_list<int>& getActionControllerSorting() override;
        std::optional<MWBase::ActionBinding> getActionBinding(int action, bool keyboard) const override;
        std::shared_ptr<MWBase::RebindResult> beginRebind(int action, bool keyboard) override;
        bool isRebinding() const override;
        void cancelRebind() override;
        std::size_t getBindingRevision() const override;
        void resetToDefaultKeyBindings() override;
        void resetToDefaultControllerBindings() override;

        void setJoystickLastUsed(bool enabled) override;
        bool joystickLastUsed() override;
        std::string getControllerButtonIcon(int button) override;
        std::string getControllerAxisIcon(int axis) override;

        size_t countSavedGameRecords() const override;
        void write(ESM::ESMWriter& writer, Loading::Listener& progress) override;
        void readRecord(ESM::ESMReader& reader, uint32_t type) override;

        void resetIdleTime() override;
        bool isIdle() const override;

        void executeAction(int action) override;

        std::vector<int> takeActions();
        void setWorldSessionActive(bool active) { mHasWorldSession = active; }
        void useScriptedControls() { mScriptedControls = true; }
        Misc::Vec2f frameLook() const { return mFrameLook; }
        using LookHandler = std::function<Misc::Vec2f(Misc::Vec2f, Misc::Vec2f)>;
        void setLookHandler(LookHandler handler) { mLookHandler = std::move(handler); }

        bool controlsDisabled() override { return mControlsDisabled; }

    private:
        void applyLook(Misc::Vec2f delta, Misc::Vec2f gyro);
        bool mHasWorldSession = false;
        bool mScriptedControls = false;
        Misc::Vec2f mFrameLook;
        std::vector<int> mActions;
        LookHandler mLookHandler;
        bool mControlsDisabled;

        void saveBindings() override;

        std::unique_ptr<SDLUtil::InputWrapper> mInputWrapper;
        std::unique_ptr<BindingsManager> mBindingsManager;
        std::unique_ptr<ControlSwitch> mControlSwitch;
        std::unique_ptr<ActionManager> mActionManager;
        std::unique_ptr<KeyboardManager> mKeyboardManager;
        std::unique_ptr<MouseManager> mMouseManager;
        std::unique_ptr<ControllerManager> mControllerManager;
        std::unique_ptr<SensorManager> mSensorManager;
        std::unique_ptr<GyroManager> mGyroManager;
    };
}
#endif
