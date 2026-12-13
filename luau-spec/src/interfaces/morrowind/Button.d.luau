export type Button = {
    Root: Frame,
    Label: TextLabel,
    Activated: Signal<InputEvent>,
    SetEnabled: (enabled: boolean) -> (),
    SetSelected: (selected: boolean) -> (),
}
