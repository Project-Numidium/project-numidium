export type MessageModalOptions = {
    Width: number?,
    Height: number?,
    Background: Widget?,
    DimBackground: boolean?,
    ZIndex: number?,
    --- Defaults to true. Only pauses single-player sessions.
    Pause: boolean?,
}

export type MessageModal = {
    Root: Frame, Panel: Frame, Content: Frame, Open: (focus: Widget?, restoreFocus: Widget?) -> (), Close: () -> boolean,
}
