export type Tooltip = {
    Root: Frame,
    Content: Frame,
    Background: ImageLabel,
    --- Show immediately above a world target's projected top edge, in viewport fractions.
    PlaceAbove: (self: Tooltip, top: number) -> (),
    Bind: (self: Tooltip, widget: Widget, populate: (content: Frame) -> ()) -> (),
    Show: (self: Tooltip, anchor: Widget?, immediate: boolean?) -> (),
    Hide: (self: Tooltip) -> (),
}
