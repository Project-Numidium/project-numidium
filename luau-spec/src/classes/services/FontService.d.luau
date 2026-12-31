export type FontService = {
    --- Default font name for widgets and measurements that omit Font.
    DefaultFont: string,
    --- Register a VFS .fnt or .nfont under fonts/ and return its name.
    --- Bitmap BaselineOffset shifts glyphs by a fraction of line height (-1 to 1, default 0).
    --- Negative moves glyphs up. Line spacing, measurement and the caret are unchanged.
    RegisterFont: (self: FontService, options: { Name: string, Source: string, BaselineOffset: number? }) -> string,
    GetFonts: (self: FontService) -> { string },
    --- Insert line breaks using the same glyph measurements as a wrapped TextLabel.
    WrapText: (self: FontService, text: string, width: number, options: { Font: string?, TextSize: number? }?) -> string,
    MeasureText: (self: FontService, text: string, options: { Font: string?, TextSize: number? }?) -> PixelVector,
}
