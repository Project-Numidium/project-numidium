local CursorService = OpenMW.Services.CursorService
local VFSService = OpenMW.Services.VFSService
local Textures = require('scripts.omw-v2.morrowind.ui.components.textures')

local cursors = {}

local function RegisterCursor(name, source, x, y, rotation)
    if not VFSService.FileExists(source) then
        return
    end

    cursors[name] = CursorService:RegisterCursor({
        Name = 'Morrowind.' .. name,
        Source = source,
        Size = {X = 32, Y = 32},
        Hotspot = {X = x, Y = y},
        Rotation = rotation,
    })
end

if OpenMW.Services.ContentService.HasFile('Morrowind.esm') then
    RegisterCursor('Arrow', Textures.CursorTextures.Arrow, 7, 0, 0)
    RegisterCursor('HorizontalResize', Textures.CursorTextures.Resize, 16, 14, 0)
    RegisterCursor('VerticalResize', Textures.CursorTextures.Resize, 17, 16, -90)
    RegisterCursor('DiagonalResize', Textures.CursorTextures.Resize, 17, 15, 45)
    RegisterCursor('DiagonalResizeReverse', Textures.CursorTextures.Resize, 15, 15, -45)
    RegisterCursor('DropGround', Textures.CursorTextures.DropGround, 0, 24, 0)

    if not CursorService.DefaultCursor then
        CursorService.DefaultCursor = cursors.Arrow
    end
end

return table.freeze(cursors)
