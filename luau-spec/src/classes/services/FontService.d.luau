export type FontService = {
    GetFonts: (self: FontService) -> { string },
    MeasureText: (self: FontService, text: string, options: { Font: string?, TextSize: number? }?) -> PixelVector,
}
