local cursorTextures = {
    Arrow = 'textures/tx_cursor.dds',
    Resize = 'textures/tx_cursormove.dds',
    DropGround = 'textures/cursor_drop_ground.dds',
}

local borderTextures = {
    Thick = {
        Top = 'textures/menu_thick_border_top.dds',
        Bottom = 'textures/menu_thick_border_bottom.dds',
        Left = 'textures/menu_thick_border_left.dds',
        Right = 'textures/menu_thick_border_right.dds',
        TopLeft = 'textures/menu_thick_border_top_left_corner.dds',
        TopRight = 'textures/menu_thick_border_top_right_corner.dds',
        BottomLeft = 'textures/menu_thick_border_bottom_left_corner.dds',
        BottomRight = 'textures/menu_thick_border_bottom_right_corner.dds',
    },
    Thin = {
        Top = 'textures/menu_thin_border_top.dds',
        Bottom = 'textures/menu_thin_border_bottom.dds',
        Left = 'textures/menu_thin_border_left.dds',
        Right = 'textures/menu_thin_border_right.dds',
        TopLeft = 'textures/menu_thin_border_top_left_corner.dds',
        TopRight = 'textures/menu_thin_border_top_right_corner.dds',
        BottomLeft = 'textures/menu_thin_border_bottom_left_corner.dds',
        BottomRight = 'textures/menu_thin_border_bottom_right_corner.dds',
    },
    Button = {
        Top = 'textures/menu_button_frame_top.dds',
        Bottom = 'textures/menu_button_frame_bottom.dds',
        Left = 'textures/menu_button_frame_left.dds',
        Right = 'textures/menu_button_frame_right.dds',
        TopLeft = 'textures/menu_button_frame_top_left_corner.dds',
        TopRight = 'textures/menu_button_frame_top_right_corner.dds',
        BottomLeft = 'textures/menu_button_frame_bottom_left_corner.dds',
        BottomRight = 'textures/menu_button_frame_bottom_right_corner.dds',
    },
    Caption = {
        Top = 'textures/menu_head_block_top.dds',
        Bottom = 'textures/menu_head_block_bottom.dds',
        Left = 'textures/menu_head_block_left.dds',
        Right = 'textures/menu_head_block_right.dds',
        TopLeft = 'textures/menu_head_block_top_left_corner.dds',
        TopRight = 'textures/menu_head_block_top_right_corner.dds',
        BottomLeft = 'textures/menu_head_block_bottom_left_corner.dds',
        BottomRight = 'textures/menu_head_block_bottom_right_corner.dds',
        Middle = 'textures/menu_head_block_middle.dds',
    },
}

local scrollTextures = {
    Horizontal = {
        Back = 'textures/omw_menu_scroll_left.dds',
        Forward = 'textures/omw_menu_scroll_right.dds',
        Thumb = 'textures/omw_menu_scroll_center_h.dds',
    },
    Vertical = {
        Back = 'textures/omw_menu_scroll_up.dds',
        Forward = 'textures/omw_menu_scroll_down.dds',
        Thumb = 'textures/omw_menu_scroll_center_v.dds',
    },
}

table.freeze(scrollTextures.Vertical)
table.freeze(scrollTextures.Horizontal)
table.freeze(borderTextures.Thick)
table.freeze(borderTextures.Thin)
table.freeze(borderTextures.Button)
table.freeze(borderTextures.Caption)

return table.freeze({
    ScrollTextures = table.freeze(scrollTextures),
    CursorTextures = table.freeze(cursorTextures),
    BorderTextures = table.freeze(borderTextures),
})
