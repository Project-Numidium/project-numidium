local CursorService = OpenMW.Services.CursorService
local VFSService = OpenMW.Services.VFSService
local Textures = require('scripts.omw-v2.ui.morrowind.textures')

local Cursors = {}

local function RegisterCursor(Name, Source, X, Y, Rotation)
    if not VFSService.FileExists(Source) then return end
    Cursors[Name] = CursorService:RegisterCursor({
        Name = 'Morrowind.' .. Name,
        Source = Source,
        Size = {X = 32, Y = 32},
        Hotspot = {X = X, Y = Y},
        Rotation = Rotation,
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
        CursorService.DefaultCursor = Cursors.Arrow
    end
end

return table.freeze(Cursors)
