declare extern type Widget with
    Name: string
    Parent: Widget?
    Size: LayoutVector
    Position: LayoutVector
    Padding: Insets
    read AbsoluteSize: PixelVector
    read AbsolutePosition: PixelVector
    MinWidth: number?
    MaxWidth: number?
    MinHeight: number?
    MaxHeight: number?
    FitWidthToContent: boolean
    FitHeightToContent: boolean
    ContributesToContentSize: boolean
    AspectRatio: number?
    DominantAxis: DominantAxis
    Visible: boolean
    Enabled: boolean
    Selectable: boolean
    Cursor: Cursor?
    Opacity: number
    Rotation: number
    ZIndex: number
    FlexGrow: number
    FlexShrink: number
    FlexAlignSelf: Alignment?
    GridColumn: number?
    GridRow: number?
    GridAlignSelf: Alignment?
    GridJustifySelf: Alignment?

    function Focus(self): ()
    function Destroy(self): ()
    function FindFirstChildByName(self, name: string): Widget?
    function FindAllChildrenByName(self, name: string): { Widget }
    function FindFirstDescendantByName(self, name: string): Widget?
    function FindAllDescendantsByName(self, name: string): { Widget }
    function FindFirstAncestorByName(self, name: string): Widget?
    function FindAllAncestorsByName(self, name: string): { Widget }

    read InputBegan: Signal<InputEvent>
    read InputChanged: Signal<InputEvent>
    read InputEnded: Signal<InputEvent>
    read PointerDown: Signal<InputEvent>
    read PointerUp: Signal<InputEvent>
    read PointerMove: Signal<InputEvent>
    read PointerEnter: Signal<InputEvent>
    read PointerLeave: Signal<InputEvent>
    read PointerWheel: Signal<InputEvent>
    read PointerWheelForward: Signal<InputEvent>
    read PointerWheelBackward: Signal<InputEvent>
    read TouchDown: Signal<InputEvent>
    read TouchUp: Signal<InputEvent>
    read TouchMove: Signal<InputEvent>
    read TouchTap: Signal<InputEvent>
    read InputCancelled: Signal<>
    read KeyDown: Signal<InputEvent>
    read KeyUp: Signal<InputEvent>
    read KeyRepeated: Signal<InputEvent>
    read TextInput: Signal<InputEvent>
    read CompositionChanged: Signal<InputEvent>
    read GamepadButtonDown: Signal<InputEvent>
    read GamepadButtonUp: Signal<InputEvent>
    read GamepadAxisChanged: Signal<InputEvent>
    read SelectionGained: Signal<>
    read SelectionLost: Signal<>
end
