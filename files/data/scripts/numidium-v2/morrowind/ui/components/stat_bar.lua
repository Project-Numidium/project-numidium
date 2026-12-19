local UI = Numidium.UI
local LayoutVector = UI.LayoutVector
local Alignment = Numidium.Enum.Alignment
local Layout = require('scripts.numidium-v2.ui.layout')
local Textures = require('scripts.numidium-v2.morrowind.ui.components.textures')
local Image = require('scripts.numidium-v2.morrowind.ui.components.image')
local Box = require('scripts.numidium-v2.morrowind.ui.components.box')
local Label = require('scripts.numidium-v2.morrowind.ui.components.label')

local StatBar = {}
StatBar.__index = StatBar

function StatBar.new(tint)
    local self = setmetatable({}, StatBar)
    self.Root = Box.new(nil, LayoutVector.new(0, 130, 0, 18))

    local track = Layout.Cell(self.Root, UI.Insets.new(2, 2, 2, 2))
    self.Fill = Image.new(track, Textures.StatBar, LayoutVector.new(1, 0, 1, 0))
    self.Fill.ColorTint = tint
    self.Fill.GridJustifySelf = Alignment.Start

    self.Caption = Label.new(self.Root, '', LayoutVector.new(1, 0, 1, 0))
    self.Caption.TextAlignH = Alignment.Center
    self.Caption.TextAlignV = Alignment.Center
    self.Caption.TextColor = UI.Morrowind.Constants.TextColor
    self.Caption.ZIndex = 1

    return self
end

function StatBar:SetValue(current, maximum)
    local fraction = if maximum > 0 then math.clamp(current / maximum, 0, 1) else 0
    self.Fill.Size = LayoutVector.new(fraction, 0, 1, 0)
    self.Caption.Text = current .. '/' .. maximum
end

return table.freeze(StatBar)
