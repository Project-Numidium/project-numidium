export type MorrowindUI = {
    Button: { new: (options: { FitWidthToContent: boolean? }?) -> Button },
    ListItem: { new: (leadingText: string?) -> Button, GetHeight: () -> number },
    DropdownButton: Constructor<Button>,
    Slider: Constructor<Slider>,
    Label: { new: (parent: Widget?, text: string?, size: LayoutVector?, position: LayoutVector?, name: string?) -> TextLabel },
    Box: { new: (parent: Widget?, size: LayoutVector?, position: LayoutVector?, thick: boolean?) -> Frame },
    Panel: Constructor<Frame>,
    TitledWindow: { new: (title: string?, options: TitledWindowOptions?) -> TitledWindow },
    MessageModal: { new: (parent: Widget, options: MessageModalOptions?) -> MessageModal },
    Dropdown: { new: (parent: Widget, onOpenChanged: ((open: boolean) -> ())?) -> Dropdown },
    ScrollPanel: { new: (options: ScrollPanelOptions?) -> ScrollPanel },
    Cursors: {
        Arrow: Cursor?, DropGround: Cursor?,
        DiagonalResize: Cursor?, DiagonalResizeReverse: Cursor?,
        HorizontalResize: Cursor?, VerticalResize: Cursor?,
    },
}
