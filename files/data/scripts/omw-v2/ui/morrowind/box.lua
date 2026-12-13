local UI = OpenMW.UI
local thinBorderWidth = 2
local Border = require('scripts.omw-v2.ui.morrowind.border')
local Textures = require('scripts.omw-v2.ui.morrowind.textures')

local function CreateBox(parent, size, position, thick)
    local frame = UI.Frame.new()

    if size then
        frame.Size = size
    end

    if position then
        frame.Position = position
    end

    frame.Parent = parent

    if thick then
        Border.new(frame, Textures.BorderTextures.Thick, 4)
    else
        Border.new(frame, Textures.BorderTextures.Thin, thinBorderWidth)
    end

    return frame
end

return table.freeze({new = CreateBox})
