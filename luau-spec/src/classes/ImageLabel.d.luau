declare extern type ImageLabel extends Widget with
    Source: (string | ImageResource)?
    --- Multiplies the image RGB channels. Opacity controls transparency separately.
    ColorTint: Color
    TileHorizontal: boolean
    TileVertical: boolean
end
