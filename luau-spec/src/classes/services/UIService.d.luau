--- CLIENT window layouts, input and focus. Each input capture is scoped to a widget subtree.
export type UIService = {
    --- Preferred number of persistent entries. Zero disables console history on disk.
    HistoryLimit: number,
    --- Local to this profile. Up to 4096 lines of 512 bytes per namespaced identifier.
    GetHistory: (self: UIService, key: string) -> {string},
    SaveHistory: (self: UIService, key: string, lines: {string}) -> boolean,
    --- One-time startup file supplied by the user for a private world.
    StartupCommands: {string}?,
    --- Return x, y, width and height as viewport fractions, then whether the window is maximized.
    --- Unset coordinates are nil so Luau can supply the defaults. Layout IDs are case-sensitive,
    --- dot-separated names such as MyMod.Tools.Inspector (letters, digits, underscores and hyphens).
    GetWindowBounds: (self: UIService, name: string) -> (number?, number?, number?, number?, boolean),
    --- Save the active layout on this client. The rectangle must fit within the viewport.
    SetWindowBounds: (self: UIService, name: string, x: number, y: number, width: number, height: number) -> (),
    --- Switch between independent regular and maximized layouts and return the new maximized state.
    ToggleMaximized: (self: UIService, name: string) -> boolean,
    --- Copy previously saved [Windows] preferences into missing fields without replacing newer values.
    ImportWindowLayout: (self: UIService, name: string, previousName: string) -> (),
    IsHUDVisible: (self: UIService) -> boolean,
    IsFullHelpEnabled: (self: UIService) -> boolean,
    SetCrosshairHighlighted: (self: UIService, highlighted: boolean) -> (),
    --- Application CLIENT only. Call once before mounting anything on this script's UI.Root.
    --- Draw above menus and dialogs, below the pointer. Widgets cannot receive focus or capture
    --- input. ReservedKeyDown remains available for toggling the overlay.
    UsePassiveOverlayLayer: (self: UIService) -> (),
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
