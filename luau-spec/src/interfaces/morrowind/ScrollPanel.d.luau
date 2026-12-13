export type ScrollPanelOptions = { AutoHideHorizontalScroll: boolean?, AutoHideVerticalScroll: boolean?, WheelStep: number? }

export type ScrollPanel = {
    Root: Frame,
    Content: Frame,
    GetPosition: () -> (number, number),
    SetPosition: (x: number, y: number) -> (),
    Reveal: (widget: Widget) -> (),
    RevealOnFocus: (widget: Widget) -> (),
}
