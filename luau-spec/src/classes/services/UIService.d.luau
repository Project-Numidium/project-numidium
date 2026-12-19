--- Input and focus for application CLIENT interfaces. Each capture is scoped to a widget subtree.
export type UIService = {
    IsHUDVisible: (self: UIService) -> boolean,
    IsFullHelpEnabled: (self: UIService) -> boolean,
    SetCrosshairHighlighted: (self: UIService, highlighted: boolean) -> (),
    --- Suspend gameplay input and restrict interaction to this widget and its children.
    --- Captures can nest. Release a capture or hide, detach or destroy its root to restore the previous one.
    CaptureInput: (self: UIService, root: Widget, options: InputCaptureOptions?) -> InputCapture,
    --- Current pointer position in UI coordinates.
    GetPointerPosition: (self: UIService) -> (number, number),
    --- Hit-test UI coordinates against interactive widgets, independent of pointer capture.
    IsPointOverUI: (self: UIService, x: number, y: number) -> boolean,
    --- The keyboard or controller focus in this screen, if any.
    GetFocusedWidget: (self: UIService) -> Widget?,
    --- True while a Luau capture exists, including while temporarily covered by native UI.
    IsInputCaptured: (self: UIService) -> boolean,
    IsNativeUIActive: (self: UIService) -> boolean,
    --- Application CLIENT only. A native window refused a request to close.
    NativeCloseBlocked: Signal<>?,
    --- World CLIENT only. A localized, non-interactive engine message for the game's UI.
    Notification: Signal<string>?,
    --- The current simulation pause state in a running local game.
    IsPaused: (self: UIService) -> boolean,
}
