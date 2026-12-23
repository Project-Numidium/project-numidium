export type TitledWindowOptions = {
    Pinnable: boolean?,
    Pinned: boolean?,
    --- Called after a drag or resize, with the new bounds in UI pixels.
    OnBoundsChanged: ((x: number, y: number, width: number, height: number) -> ())?,
    InitialWidth: number?, InitialHeight: number?, MinimumWidth: number?, MinimumHeight: number?, ViewportMargin: number?,
}

export type TitledWindow = {
    --- Fired when the player toggles the pin. SetPinned updates the display silently.
    PinnedChanged: Signal<boolean>,
    SetPinned: (pinned: boolean) -> (),
    --- Restore and track this layout in the client's window settings after parenting the window.
    UseSavedBounds: (name: "Inventory" | "InventoryContainer" | "Container" | "Stats" | "Magic" | "Map" | "Dialogue") -> (),
    Root: Frame, Heading: TextLabel, FitViewport: () -> (), CancelDrag: () -> (), RefreshAppearance: () -> (),
}
