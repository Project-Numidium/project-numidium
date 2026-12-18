export type InputCaptureOptions = {
    --- A selectable widget inside the captured subtree.
    InitialFocus: Widget?,
    --- During gameplay, use a free or confined pointer, or lock and hide it for keyboard-only interaction.
    --- Defaults to the player's UI cursor preference.
    CursorMode: CursorMode?,
    --- Request a pause in private play. Defaults to false. Multiplayer continues to simulate.
    Pause: boolean?,
    --- Application CLIENT only. Allow saving while this capture and its children are active.
    AllowSaving: boolean?,
    --- Application CLIENT only. Capture input above a non-modal native window.
    OverNativeUI: boolean?,
}
