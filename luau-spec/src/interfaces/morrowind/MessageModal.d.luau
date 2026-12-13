export type MessageModalOptions = { Width: number?, Height: number?, Background: Widget?, ZIndex: number? }

export type MessageModal = {
    Root: Frame, Content: Frame, Open: (focus: Widget?, restoreFocus: Widget?) -> (), Close: () -> boolean,
}
