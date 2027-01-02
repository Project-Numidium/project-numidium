local Services = Numidium.Services
local Fonts = Services.FontService
local Cursors = Services.CursorService
local Colors = Numidium.Colors

local smallFont = 'Default'

local function Texture(path, width, height)
    return table.freeze({Source = 'textures/menus/' .. path .. '.dds', Width = width, Height = height})
end

local Theme = {
    Sounds = table.freeze({
        QuestNew = 'sound/fx/ui/ui_questnew.wav',
        QuestUpdate = 'sound/fx/ui/ui_questupdate.wav',
        Accept = 'sound/fx/ui/menu/ui_menu_ok.wav',
        Cancel = 'sound/fx/ui/menu/ui_menu_cancel.wav',
    }),
    QuestIcon = Texture('icons/quest/icon_miscellaneous', 64, 64),
    PauseTitle = Colors:FromHex('#304476'),
    PauseTint = Numidium.Vector3.new(1.32, 1.11, 0.72),
    QuestTitle = Colors:FromHex('#22285b'),
    QuestDate = Colors:FromHex('#aa220e'),
    TitleLeft = Texture('stats/stat_title_left', 64, 32),
    TitleRight = Texture('stats/stat_title_right', 64, 32),
    Separator = Texture('stats/stat_border_horizontal_1', 1024, 8),
    SaveFold = Texture('loading/loading_save_center_fold', 64, 512),
    SaveLines = Texture('loading/loading_save_lines', 512, 512),
    SaveFrame = Texture('loading/loading_save_wide_frame', 512, 256),
    Previous = Texture('shared/shared_arrow_left', 128, 64),
    Next = Texture('shared/shared_arrow_right', 128, 64),
    SliderParts = Texture('shared/horizontal_scrollbar_parts', 256, 64),
    SliderTrack = Texture('shared/horizontal_scrollbar_line', 1024, 16),
    Dialogue = table.freeze({
        Heard = Colors:FromHex('#a9a59b'),
        Subtitle = Colors:FromHex('#bcb9ac'),
        Up = Texture('dialog/dialog_scrollbar_up', 64, 64),
        Down = Texture('dialog/dialog_scrollbar_down', 64, 64),
        Line = Texture('dialog/dialog_scrollbar_line', 16, 1024),
        Marker = Texture('dialog/dialog_scrollbar_marker', 64, 64),
        Goodbye = Texture('dialog/dialog_button_goodbye', 64, 64),
        GoodbyeHit = Texture('dialog/dialog_button_goodbye_hit', 64, 64),
    }),
    ScrollParts = Texture('shared/all_general_scrollbar', 64, 128),
    LongButton = Texture('shared/shared_button_long_off', 256, 64),
    LongButtonHover = Texture('shared/shared_button_long_on', 256, 64),
    Selection = Texture('dialog/dialog_selection_full', 2048, 64),
    SelectionEnd = Texture('dialog/dialog_selection_cut', 128, 64),
    Paper = Texture('genericbackground/center_background', 1024, 1024),
    Corners = Texture('genericbackground/edge_corners', 128, 128),
    Horizontal = Texture('genericbackground/edge_horizontal', 1024, 128),
    Vertical = Texture('genericbackground/edge_vertical', 128, 1024),
    Focus = table.freeze({
        Center = Texture('focus/focus_center_x4', 4, 4),
        Top = Texture('focus/focus_top', 1024, 16),
        Bottom = Texture('focus/focus_bottom', 1024, 16),
        Left = Texture('focus/focus_left', 8, 256),
        Right = Texture('focus/focus_right', 16, 256),
        TopLeft = Texture('focus/focus_top_left', 32, 32),
        TopRight = Texture('focus/focus_top_right', 32, 16),
        BottomLeft = Texture('focus/focus_bottom_left', 8, 32),
        BottomRight = Texture('focus/focus_bottom_right', 16, 16),
        FadeRight = Texture('focus/focus_bottom_right_fade_right', 8, 8),
        FadeBottom = Texture('focus/focus_bottom_right_fade_bottom', 8, 8),
    }),
    Background = 'textures/menus/loading/loading_background.dds',
    Logo = 'textures/menus/loading/tes_oblivion_logo_final.dds',
    Transition = 'textures/menus/loading/tes_oblivion_logo_bink.dds',
    Arrow = 'textures/menus/misc/cursor.dds',
    Ribbons = table.freeze({
        Health = {Empty = Texture('hud/hud_ribbon_health_empty', 256, 16), Full = Texture('hud/hud_ribbon_health_full', 256, 16)},
        Magicka = {Empty = Texture('hud/hud_ribbon_magic_empty', 256, 16), Full = Texture('hud/hud_ribbon_magic_full', 256, 16)},
        Fatigue = {Empty = Texture('hud/hud_ribbon_fatigue_empty', 256, 16), Full = Texture('hud/hud_ribbon_fatigue_full', 256, 16)},
    }),
    RibbonSlider = Texture('shared/ribbon_slider', 16, 16),
    HandToHand = Texture('icons/weapons/handtohand', 64, 64),
    DefaultWeapon = Texture('icons/icon_hud_default_weapon', 64, 64),
    DefaultMagic = Texture('icons/icon_hud_default_magic', 64, 64),
    CompassFrame = Texture('hud/hud_compass_frame', 256, 128),
    CompassFace = Texture('hud/hud_compass_face', 2048, 64),
    CompassBack = Texture('hud/hud_back', 1024, 128),
    ActivateIcons = Texture('shared/all_small_activate_icons', 512, 32),
    SmallIcons = Texture('shared/all_small_icons', 512, 32),
    Crime = Colors:FromHex('#ff6868'),
    Normal = Colors:FromHex('#ffffff'),
    Reticle = 'textures/menus/misc/hud_reticle.dds',
    Highlight = Colors:FromHex('#ffe6b4'),
    Normal = Colors:FromHex('#752e17'),
    Version = Colors:FromHex('#d39c5b'),
}

local function RegisterFont(name, file, baselineOffset)
    local path = 'fonts/' .. file .. '.fnt'

    if not Services.VFSService.FileExists(path) then
        return Fonts.DefaultFont
    end

    return Fonts:RegisterFont({Name = 'Oblivion.' .. name, Source = path, BaselineOffset = baselineOffset})
end

function Theme.Initialize()
    -- Center the Kingthings capitals in the line box at every UI scale.
    Fonts.DefaultFont = RegisterFont('Regular', 'kingthings_regular', -6 / 28)
    RegisterFont('Shadowed', 'kingthings_shadowed', -7.5 / 35)
    smallFont = RegisterFont('Small', 'tahoma_bold_small')
    RegisterFont('Daedric', 'daedric_font')
    RegisterFont('Handwritten', 'handwritten')

    if Services.VFSService.FileExists(Theme.Arrow) then
        Cursors.DefaultCursor = Cursors:RegisterCursor({
            Name = 'Oblivion.Arrow',
            Source = Theme.Arrow,
            Size = {X = 32, Y = 32},
            Hotspot = {X = 0, Y = 0},
        })
    end
end

function Theme.PlaySound(path)
    local SoundService = Services.SoundService
    return path ~= nil and SoundService ~= nil and SoundService:PlaySoundFile(path)
end

function Theme.GetSmallFont()
    -- World UI has a separate Luau environment from the title's font registration.
    if smallFont == 'Default' and table.find(Fonts:GetFonts(), 'Oblivion.Small') then
        smallFont = 'Oblivion.Small'
    end
    return smallFont
end

return table.freeze(Theme)
