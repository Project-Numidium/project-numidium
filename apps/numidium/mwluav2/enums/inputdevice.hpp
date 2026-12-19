#ifndef NUMIDIUM_MWLUAV2_ENUMS_INPUTDEVICE_HPP
#define NUMIDIUM_MWLUAV2_ENUMS_INPUTDEVICE_HPP

namespace LuaV2
{
    enum class PreferredInput
    {
        KeyboardAndMouse,
        Gamepad,
        Touch
    };

    enum class InputDevice
    {
        Keyboard,
        Controller,
        Pointer,
        Touch,
        Sensor
    };
}

#endif
