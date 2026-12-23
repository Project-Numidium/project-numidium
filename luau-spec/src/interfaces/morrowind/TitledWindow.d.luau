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
    --- After parenting, restore and track a namespaced layout such as MyMod.Inspector.
    --- Set Position and Size first to provide initial bounds for a custom window.
    UseSavedBounds: (name: string) -> (),
    Root: Frame, Heading: TextLabel, FitViewport: () -> (), CancelDrag: () -> (), RefreshAppearance: () -> (),
}
