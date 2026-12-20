local UI = Numidium.UI
local Layout = require('scripts.numidium-v2.ui.layout')
local Image = require('scripts.numidium-v2.morrowind.ui.components.image')
local Textures = require('scripts.numidium-v2.morrowind.ui.components.textures')

local Sneak = {}
Sneak.__index = Sneak

function Sneak.new(parent)
    local self = setmetatable({}, Sneak)
    self.Root = UI.Morrowind.Box.new(parent, UI.LayoutVector.new(0, 36, 0, 36), nil, false, true)
    self.Root.Name = 'Sneak'

    local cell = Layout.Cell(self.Root, UI.Insets.new(2, 2, 2, 2))
    Image.new(cell, Textures.Sneak, UI.LayoutVector.new(1, 0, 1, 0))

    return self
end

function Sneak:Update(actor)
    self.Root.Visible = actor:GetAttribute('SneakUndetected') == true
end

return table.freeze(Sneak)
