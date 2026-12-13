export type Enum = {
    Alignment: { Start: Alignment, Center: Alignment, End: Alignment, Stretch: Alignment },
    Justification: {
        Start: Justification, Center: Justification, End: Justification,
        SpaceBetween: Justification, SpaceAround: Justification, SpaceEvenly: Justification,
    },
    FlexDirection: { Row: FlexDirection, Column: FlexDirection },
    DominantAxis: { X: DominantAxis, Y: DominantAxis },
    GridTrackKind: { Auto: GridTrackKind, Pixels: GridTrackKind, Fraction: GridTrackKind },
    InputDevice: {
        Keyboard: InputDevice, Controller: InputDevice, Pointer: InputDevice,
        Touch: InputDevice, Sensor: InputDevice,
    },
    WindowMode: { Fullscreen: WindowMode, BorderlessFullscreen: WindowMode, Windowed: WindowMode },
    VSyncMode: { Disabled: VSyncMode, Enabled: VSyncMode, Adaptive: VSyncMode },
}
