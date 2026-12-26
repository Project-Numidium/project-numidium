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

StatBar.Vitals = table.freeze({
    {Id = 'Health', Key = 'sHealth', Help = 'sHealthDesc', Color = '#c83c1e', ColorKey = 'health'},
    {Id = 'Magicka', Key = 'sMagic', Help = 'sMagDesc', Color = '#35459f', ColorKey = 'magic'},
    {Id = 'Fatigue', Key = 'sFatigue', Help = 'sFatDesc', Color = '#00963c', ColorKey = 'fatigue'},
})

function StatBar.Compact(tint, width, height)
    return StatBar.new(tint, LayoutVector.new(0, width, 0, height), height - 4)
end

function StatBar.new(tint, size, trackHeight)
    local self = setmetatable({}, StatBar)
    self.Root = Box.new(nil, size or LayoutVector.new(0, 130, 0, 18), nil, false, trackHeight ~= nil)

    local track = Layout.Cell(self.Root, UI.Insets.new(2, 2, 2, 2))

    self.FillHeight = 1

    if trackHeight then
        -- The HUD uses the first eight (or two) rows of the 16px gradient.
        -- Let the track clip the bottom instead of squeezing the full image.
        self.FillHeight = 16 / trackHeight
        track = Image.new(track, 'white', LayoutVector.new(1, 0, 1, 0))
        track.ColorTint = Numidium.Colors:FromHex('#000000')
    end

    self.Fill = Image.new(track, Textures.StatBar, LayoutVector.new(1, 0, 1, 0))
    self.Fill.ColorTint = tint
    self.Fill.GridJustifySelf = Alignment.Start

    if trackHeight then
        return self
    end

    self.Caption = Label.new(self.Root, '', LayoutVector.new(1, 0, 1, 0))
    self.Caption.TextAlignH = Alignment.Center
    self.Caption.TextAlignV = Alignment.Center
    self.Caption.TextColor = UI.Morrowind.Constants.TextColor
    self.Caption.ZIndex = 1

    return self
end

function StatBar:SetValue(current, maximum)
    if current == self.Current and maximum == self.Maximum then
        return
    end

    self.Current = current
    self.Maximum = maximum

    local fraction = if maximum > 0 then math.clamp(current / maximum, 0, 1) else 0
    self.Fill.Size = LayoutVector.new(fraction, 0, self.FillHeight, 0)
    if self.Caption then
        self.Caption.Text = current .. '/' .. maximum
    end

    if self.RefreshTooltip then
        self.RefreshTooltip()
    end
end

function StatBar:BindVitalTooltip(widget, tooltip, populate)
    tooltip:Bind(widget, populate)
    self.RefreshTooltip = function()
        if tooltip.Hovered == widget and tooltip.Root.Visible then
            populate()
        end
    end
end

function StatBar:SetVital(id, vital)
    local current = math.modf(vital.Current or 0)
    local maximum = math.floor(vital.Maximum or 0)

    if id ~= 'Fatigue' then
        current = math.max(0, current)
    end

    self:SetValue(current, maximum)
end

return table.freeze(StatBar)
