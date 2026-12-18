declare extern type TextLabel extends Widget with
    Text: string
    TextWrapped: boolean
    Font: string
    TextSize: number
    TextColor: (Color | number)?
    TextAlignH: Alignment
    TextAlignV: Alignment
    TextAlignment: Alignment
end
