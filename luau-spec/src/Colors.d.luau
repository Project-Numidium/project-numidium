export type Colors = {
    --- Red, green, and blue components range from 0 to 255.
    --- @param r Red intensity.
    --- @param g Green intensity.
    --- @param b Blue intensity.
    --- @return An opaque color with the supplied RGB components.
    FromRGB: (self: Colors, r: number, g: number, b: number) -> Color,
    --- Hue is in degrees and wraps at 360. Saturation and lightness range from 0 to 1.
    FromHSL: (self: Colors, h: number, s: number, l: number) -> Color,
    --- Parses a #RRGGBB string.
    FromHex: (self: Colors, hex: string) -> Color,
}
