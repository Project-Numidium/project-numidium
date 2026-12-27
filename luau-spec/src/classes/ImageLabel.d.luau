declare extern type ImageLabel extends Widget with
    Source: (string | ImageResource)?
    --- Multiplies the image RGB channels. Opacity controls transparency separately.
    ColorTint: Color
    --- Add alpha-weighted image color to the background instead of covering it. Defaults to false.
    Additive: boolean
    TileHorizontal: boolean
    TileVertical: boolean
end
