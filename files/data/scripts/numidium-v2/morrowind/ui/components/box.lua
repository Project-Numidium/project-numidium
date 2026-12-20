local UI = Numidium.UI
local thinBorderWidth = 2
local Border = require('scripts.numidium-v2.morrowind.ui.components.border')
local Textures = require('scripts.numidium-v2.morrowind.ui.components.textures')

local Box = {}

function Box.new(parent, size, position, thick, tileEdges)
    local frame = UI.Frame.new()

    if size then
        frame.Size = size
    end

    if position then
        frame.Position = position
    end

    frame.Parent = parent

    if thick then
        Border.new(frame, Textures.BorderTextures.Thick, 4, tileEdges)
    else
        Border.new(frame, Textures.BorderTextures.Thin, thinBorderWidth, tileEdges)
    end

    return frame
end

return table.freeze(Box)
