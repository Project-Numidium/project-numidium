declare extern type ImageLabel extends Widget with
    Source: (string | ImageResource)?
    --- Multiplies the image RGB channels. Opacity controls transparency separately.
    ColorTint: Color
    --- Add alpha-weighted image color to the background instead of covering it. Defaults to false.
    Additive: boolean
    --- Normalized top-left source coordinates before tiling. Components range from 0 to 1 and default to 0.
    UVOffset: Vector2
    --- Normalized source extent before tiling. Components range from 0 to 1 and default to 1.
    UVSize: Vector2
    TileHorizontal: boolean
    TileVertical: boolean
end
