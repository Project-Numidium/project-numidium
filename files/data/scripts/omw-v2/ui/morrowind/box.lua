local UI = OpenMW.UI
local ThinBorderWidth = 2
local Border = require('scripts.omw-v2.ui.morrowind.border')
local Textures = require('scripts.omw-v2.ui.morrowind.textures')

local function CreateBox(Parent, Size, Position, Thick)
    local Frame = UI.Frame.new()
    if Size then Frame.Size = Size end
    if Position then Frame.Position = Position end
    Frame.Parent = Parent
    local Paths = if Thick then Textures.BorderTextures.Thick else Textures.BorderTextures.Thin
    Border.new(Frame, Paths, if Thick then 4 else ThinBorderWidth)
    return Frame
end

return table.freeze({new = CreateBox})
