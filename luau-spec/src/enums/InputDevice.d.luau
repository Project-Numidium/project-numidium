declare extern type InputDevice with
    read Name: "Keyboard" | "Controller" | "Pointer" | "Touch" | "Sensor"
    read Value: number
end

declare extern type PreferredInput with
    read Name: "KeyboardAndMouse" | "Gamepad" | "Touch"
    read Value: number
end
