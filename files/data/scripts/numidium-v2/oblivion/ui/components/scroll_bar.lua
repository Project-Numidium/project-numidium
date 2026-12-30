local UI = Numidium.UI
local LayoutVector = UI.LayoutVector
local Artwork = require('scripts.numidium-v2.oblivion.ui.components.artwork')
local Slider = require('scripts.numidium-v2.oblivion.ui.components.slider')
local Theme = require('scripts.numidium-v2.oblivion.ui.theme')

local ScrollBar = {}
ScrollBar.__index = ScrollBar
setmetatable(ScrollBar, {__index = Slider})

function ScrollBar.new(parent, changed)
    return setmetatable(Slider.new(parent, changed, true), ScrollBar)
end

function ScrollBar:Resize(height, scale)
    local width = math.max(1, math.round(20 * scale))
    local cap = math.round(32 * scale)
    local thumb = math.round(42 * scale)
    local parts = Theme.ScrollParts

    self.Root.Size = LayoutVector.new(0, width, 0, height)
    self:CreateTrack(height, cap, thumb, width, 0)
    Artwork.Region(self.Track, parts, scale, 0, cap, width, height - 2 * cap, cap)
    Artwork.Region(self.Track, parts, scale, 0, 0, width, cap)
    Artwork.Region(self.Track, parts, scale, 0, height - cap, width, cap, 0, math.round(98 * scale))
    Artwork.Region(self.Thumb, parts, scale, 0, 0, width, thumb, 0, cap)
end

return table.freeze(ScrollBar)
