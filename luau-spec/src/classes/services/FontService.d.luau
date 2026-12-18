export type FontService = {
    GetFonts: (self: FontService) -> { string },
    --- Insert line breaks using the same glyph measurements as a wrapped TextLabel.
    WrapText: (self: FontService, text: string, width: number, options: { Font: string?, TextSize: number? }?) -> string,
    MeasureText: (self: FontService, text: string, options: { Font: string?, TextSize: number? }?) -> PixelVector,
}
