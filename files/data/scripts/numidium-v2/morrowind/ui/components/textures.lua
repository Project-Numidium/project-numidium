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
    PinUp = table.freeze({
        Top = 'textures/menu_rightbuttonup_top.dds',
        Bottom = 'textures/menu_rightbuttonup_bottom.dds',
        Left = 'textures/menu_rightbuttonup_left.dds',
        Right = 'textures/menu_rightbuttonup_right.dds',
        TopLeft = 'textures/menu_rightbuttonup_top_left.dds',
        TopRight = 'textures/menu_rightbuttonup_top_right.dds',
        BottomLeft = 'textures/menu_rightbuttonup_bottom_left.dds',
        BottomRight = 'textures/menu_rightbuttonup_bottom_right.dds',
        Center = 'textures/menu_rightbuttonup_center.dds',
    }),
    PinDown = table.freeze({
        Top = 'textures/menu_rightbuttondown_top.dds',
        Bottom = 'textures/menu_rightbuttondown_bottom.dds',
        Left = 'textures/menu_rightbuttondown_left.dds',
        Right = 'textures/menu_rightbuttondown_right.dds',
        TopLeft = 'textures/menu_rightbuttondown_top_left.dds',
        TopRight = 'textures/menu_rightbuttondown_top_right.dds',
        BottomLeft = 'textures/menu_rightbuttondown_bottom_left.dds',
        BottomRight = 'textures/menu_rightbuttondown_bottom_right.dds',
        Center = 'textures/menu_rightbuttondown_center.dds',
    }),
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
        Back = 'textures/numidium_menu_scroll_left.dds',
        Forward = 'textures/numidium_menu_scroll_right.dds',
        Thumb = 'textures/numidium_menu_scroll_center_h.dds',
    },
    Vertical = {
        Back = 'textures/numidium_menu_scroll_up.dds',
        Forward = 'textures/numidium_menu_scroll_down.dds',
        Thumb = 'textures/numidium_menu_scroll_center_v.dds',
    },
}

table.freeze(scrollTextures.Vertical)
table.freeze(scrollTextures.Horizontal)
table.freeze(borderTextures.Thick)
table.freeze(borderTextures.Thin)
table.freeze(borderTextures.Button)
table.freeze(borderTextures.Caption)

return table.freeze({
    StatBar = 'textures/menu_bar_gray.dds',
    HandToHand = 'icons/k/stealth_handtohand.dds',
    WerewolfHand = 'icons/k/tx_werewolf_hand.dds',
    Sneak = 'icons/k/stealth_sneak.dds',
    StatIcons = table.freeze({
        Health = 'icons/k/health.dds',
        Magicka = 'icons/k/magicka.dds',
        Fatigue = 'icons/k/fatigue.dds',
    }),
    ItemFrames = table.freeze({
        Equipped = 'textures/menu_icon_equip.dds',
        Magic = 'textures/menu_icon_magic.dds',
        Barter = 'textures/menu_icon_barter.dds',
        MagicBarter = 'textures/menu_icon_magic_barter.dds',
        MagicEquipped = 'textures/menu_icon_magic_equip.dds',
    }),
    ScrollTextures = table.freeze(scrollTextures),
    CursorTextures = table.freeze(cursorTextures),
    BorderTextures = table.freeze(borderTextures),
})
