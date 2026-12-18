export type Tooltip = {
    Root: Frame,
    Content: Frame,
    Bind: (self: Tooltip, widget: Widget, populate: (content: Frame) -> ()) -> (),
    Show: (self: Tooltip, anchor: Widget?, immediate: boolean?) -> (),
    Hide: (self: Tooltip) -> (),
}
