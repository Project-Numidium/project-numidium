declare extern type TextBox extends Widget with
    Text: string
    Font: string
    TextSize: number
    TextColor: (Color | number)?
    TextAlignH: Alignment
    Masked: boolean
    --- Wrap long lines and insert newlines on Enter. Ignored when Masked is true.
    MultiLine: boolean
    read TextChanged: Signal<string>
    --- Fires with the current text when the focused editor accepts Enter or keypad Enter.
    read Submitted: Signal<string>
end
