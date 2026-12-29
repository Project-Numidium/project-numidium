#include "../../numidium/mwluav2/classes/services/userinput.hpp"
#include "../../numidium/mwluav2/classes/widgetclicks.hpp"
#include "../../../components/sdlutil/display.hpp"

#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>

#include <iostream>
#include <stdexcept>

namespace
{
    using namespace LuaV2;

    void check(bool condition, const char* message)
    {
        if (!condition)
            throw std::runtime_error(message);
    }

    SDL_JoystickID attachGamepad()
    {
        SDL_VirtualJoystickDesc description{};
        SDL_INIT_INTERFACE(&description);
        description.type = SDL_JOYSTICK_TYPE_GAMEPAD;
        description.nbuttons = SDL_GAMEPAD_BUTTON_COUNT;
        description.naxes = SDL_GAMEPAD_AXIS_COUNT;
        const auto id = SDL_AttachVirtualJoystick(&description);
        check(id != 0 && SDL_IsGamepad(id), "Failed to attach a virtual gamepad");
        return id;
    }

    int dispatch(UserInput& input, InputSignal signal, SDL_JoystickID id)
    {
        SDL_Event event{};
        while (SDL_PollEvent(&event))
            input.observe(event);
        int count = 0;
        for (auto& queued : input.takeEvents())
        {
            if (input.apply(queued).has_value() && queued.mSignal == signal && queued.mDeviceId == id)
                ++count;
        }
        return count;
    }

    void testWindowPlacement()
    {
        const SDL_Rect area{ -1920, 0, 1920, 1032 };
        const auto normal = SDLUtil::fitWindow(area, { 100, 60, 1280, 720 }, 31, 8, 8, 8, false);
        check(normal.x == -1820 && normal.y == 60 && normal.w == 1280 && normal.h == 720,
            "Restored window moved on a secondary display");
        const auto large = SDLUtil::fitWindow(area, { -10, -100, 1920, 1009 }, 31, 8, 8, 8, false);
        check(large.x == -1912 && large.y == 31 && large.w == 1904 && large.h == 993,
            "Window decorations extend outside the work area");
        const auto moved = SDLUtil::fitWindow({ 0, 48, 1280, 720 }, { 1500, 900, 800, 600 }, 30, 5, 5, 5, false);
        check(moved.x == 475 && moved.y == 163, "Window was lost after a display change");
        const auto centered = SDLUtil::fitWindow(area, { 0, 0, 800, 600 }, 0, 0, 0, 0, true);
        check(centered.x == -1360 && centered.y == 216, "New borderless window was not centered");
    }

    void testWidgetClicks()
    {
        struct Row {};
        WidgetClicks<Row> clicks;
        const auto first = std::make_shared<Row>();
        const auto second = std::make_shared<Row>();
        SDL_MouseButtonEvent button{};
        button.button = SDL_BUTTON_LEFT;
        const auto click = [&](const std::shared_ptr<Row>& row, Uint8 rawCount) {
            button.clicks = rawCount;
            button.clicks = clicks.press(button, row.get());
            clicks.complete(button, row);
            return button.clicks;
        };

        check(click(first, 1) == 1, "First click counted as a double-click");
        check(click(second, 2) == 1, "Click on another save accepted the new row");
        check(click(second, 3) == 2, "Second click on the same save did not accept it");
        check(click(first, 4) == 1, "Returning to an earlier row resumed its old sequence");
        check(click(first, 1) == 1, "SDL double-click timeout ignored");
        button.which = 2;
        check(click(first, 2) == 1, "Clicks crossed pointer devices");
        button.button = SDL_BUTTON_RIGHT;
        check(click(first, 3) == 1, "Clicks crossed pointer buttons");
        button.clicks = 4;
        clicks.press(button, first.get());
        check(click(first, 5) == 1, "Cancelled press counted toward a double-click");
        clicks.press(button, nullptr);
        check(click(first, 6) == 1, "Click outside the UI did not interrupt the sequence");
    }

    void testInput()
    {
        // The dummy driver creates an unfocused window. Only the test accepts background events.
        SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, "1");
        check(SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMEPAD), "Could not initialize SDL");
        SDL_Window* window = SDL_CreateWindow("Input test", 320, 240, SDL_WINDOW_HIDDEN);
        check(window != nullptr, "Could not create the test window");

        const auto first = attachGamepad();
        UserInput input;
        input.initialize(window);
        check(input.devices().contains({ InputDevice::Controller, first }), "Missing startup gamepad");
        check(dispatch(input, InputSignal::GamepadConnected, first) == 0, "Duplicate startup connection");

        const auto second = attachGamepad();
        check(dispatch(input, InputSignal::GamepadConnected, second) == 1, "Missing gamepad connection");
        check(input.gamepadEnabled() && input.preferredInput() == PreferredInput::KeyboardAndMouse,
            "Plugging in a controller should not take focus");

        SDL_Event event{};
        event.type = SDL_EVENT_WINDOW_FOCUS_GAINED;
        input.observe(event);
        event = {};
        event.type = SDL_EVENT_GAMEPAD_AXIS_MOTION;
        event.gaxis.which = second;
        event.gaxis.value = 500;
        input.observe(event);
        dispatch(input, InputSignal::GamepadAxisChanged, second);
        check(input.preferredInput() == PreferredInput::KeyboardAndMouse, "Stick drift changed input mode");

        auto* pad = SDL_OpenGamepad(second);
        check(pad != nullptr, "Failed to open virtual gamepad");
        check(SDL_SetJoystickVirtualButton(SDL_GetGamepadJoystick(pad), SDL_GAMEPAD_BUTTON_SOUTH, true),
            "Could not press the virtual gamepad button");
        check(dispatch(input, InputSignal::GamepadButtonDown, second) == 1, "Missing gamepad button event");
        check(input.preferredInput() == PreferredInput::Gamepad, "Button did not select gamepad mode");

        event = {};
        event.type = SDL_EVENT_MOUSE_MOTION;
        event.motion.xrel = 2;
        input.observe(event);
        dispatch(input, InputSignal::PointerMove, 0);
        check(input.preferredInput() == PreferredInput::KeyboardAndMouse, "Mouse movement did not restore pointer mode");

        event = {};
        event.type = SDL_EVENT_GAMEPAD_AXIS_MOTION;
        event.gaxis.which = second;
        event.gaxis.value = 20000;
        input.observe(event);
        dispatch(input, InputSignal::GamepadAxisChanged, second);
        check(input.preferredInput() == PreferredInput::Gamepad, "Stick input did not restore gamepad mode");

        SDL_CloseGamepad(pad);
        check(SDL_DetachVirtualJoystick(second), "Failed to detach second gamepad");
        check(dispatch(input, InputSignal::GamepadDisconnected, second) == 1, "Missing gamepad disconnection");
        check(input.gamepadEnabled(), "Disconnecting one gamepad removed the other");
        check(SDL_DetachVirtualJoystick(first), "Failed to detach first gamepad");
        check(dispatch(input, InputSignal::GamepadDisconnected, first) == 1, "Missing first disconnection");
        if (!input.gamepadEnabled())
            check(input.preferredInput() == PreferredInput::KeyboardAndMouse, "Gamepad mode remained active");

        const auto reconnected = attachGamepad();
        check(dispatch(input, InputSignal::GamepadConnected, reconnected) == 1, "Missing reconnection");
        check(!input.devices().contains({ InputDevice::Controller, second }), "Stale gamepad after reconnection");
        check(SDL_DetachVirtualJoystick(reconnected), "Failed to detach reconnected gamepad");

        event = {};
        event.type = SDL_EVENT_KEY_DOWN;
        event.key.windowID = SDL_GetWindowID(window);
        for (SDL_Scancode key : { SDL_SCANCODE_F2, SDL_SCANCODE_F3, SDL_SCANCODE_F4 })
        {
            event.key.scancode = key;
            event.key.repeat = false;
            const auto* press = input.observe(event);
            check(press && press->isReservedPress(), "Missing reserved key press");
            event.key.repeat = true;
            check(!input.observe(event)->isReservedPress(), "Held shortcut repeated");
            event.key.repeat = false;
            check(!input.observe(event, true)->isReservedPress(), "Rebinding triggered a shortcut");
        }
        event.key.scancode = SDL_SCANCODE_A;
        check(!input.observe(event)->isReservedPress(), "Ordinary key escaped modal input");
        input.takeEvents();

        char text[] = "abc";
        event = {};
        event.type = SDL_EVENT_TEXT_INPUT;
        event.text.text = text;
        input.observe(event);
        text[0] = 'z';
        const auto queued = input.takeEvents();
        check(queued.size() == 1 && queued.front().mText == "abc", "Queued text referenced SDL storage");
        SDL_DestroyWindow(window);
    }
}

int main(int, char**)
{
    SDL_SetMainReady();
    try
    {
        testWindowPlacement();
        testWidgetClicks();
        testInput();
        SDL_Quit();
        return 0;
    }
    catch (const std::exception& e)
    {
        std::cerr << e.what() << ": " << SDL_GetError() << '\n';
        SDL_Quit();
        return 1;
    }
}
