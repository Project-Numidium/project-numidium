local Services = Numidium.Services
local Fonts = Services.FontService
local Cursors = Services.CursorService
local Colors = Numidium.Colors

local smallFont = 'Default'

local Theme = {
    Background = 'textures/menus/loading/loading_background.dds',
    Logo = 'textures/menus/loading/tes_oblivion_logo_final.dds',
    Transition = 'textures/menus/loading/tes_oblivion_logo_bink.dds',
    Arrow = 'textures/menus/misc/cursor.dds',
    Normal = Colors:FromHex('#752e17'),
    Highlight = Colors:FromHex('#ba541e'),
    Pressed = Colors:FromHex('#461d10'),
    Version = Colors:FromHex('#d39c5b'),
}

local function RegisterFont(name, file)
    local path = 'fonts/' .. file .. '.fnt'

    if not Services.VFSService.FileExists(path) then
        return Fonts.DefaultFont
    end

    return Fonts:RegisterFont({Name = 'Oblivion.' .. name, Source = path})
end

function Theme.Initialize()
    Fonts.DefaultFont = RegisterFont('Regular', 'kingthings_regular')
    RegisterFont('Shadowed', 'kingthings_shadowed')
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

function Theme.GetSmallFont()
    return smallFont
end

return table.freeze(Theme)
