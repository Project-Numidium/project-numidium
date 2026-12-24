local UI = Numidium.UI
local LayoutVector = UI.LayoutVector
local Enum = Numidium.Enum
local Button = require('scripts.numidium-v2.ui.components.button')
local Signal = require('scripts.numidium-v2.signal')
local Image = require('scripts.numidium-v2.morrowind.ui.components.image')
local ItemFrames = require('scripts.numidium-v2.morrowind.ui.components.textures').ItemFrames
local side = 42
local iconSize = LayoutVector.new(0, 32, 0, 32)
local shadowColor = Numidium.Colors:FromHex('#000000')

local ItemSlot = {}
ItemSlot.__index = ItemSlot

function ItemSlot.new()
    local self = setmetatable({}, ItemSlot)
    local button = Button.new()

    self.Root = button.Root
    self.Root.Name = 'ItemSlot'
    self.Root.Size = LayoutVector.new(0, side, 0, side)
    self.Activated = button.Activated
    self.Highlighted = Signal.new()

    -- The frame texture already includes the gap between adjacent slots.
    local clip = UI.Frame.new()
    clip.Size = LayoutVector.new(1, 0, 1, 0)
    clip.Parent = self.Root
    self.Content = clip

    -- MW_ItemIcon maps the upper-left 44 pixels of a 64-pixel texture onto the full slot.
    self.Decoration = Image.new(clip, '', LayoutVector.new(64 / 44, 0, 64 / 44, 0))

    self.Shadow = Image.new(self.Root, '', iconSize)
    self.Shadow.Position = LayoutVector.new(0, 9, 0, 9)
    self.Shadow.ColorTint = shadowColor
    self.Shadow.Opacity = 0.5

    self.Icon = Image.new(self.Root, '', iconSize)
    self.Icon.Position = LayoutVector.new(0, 5, 0, 5)

    self.Count = UI.Morrowind.Label.new(self.Root, '', LayoutVector.new(0, 32, 0, 18))
    self.Count.Position = LayoutVector.new(0, 5, 0, 19)
    self.Count.TextAlignH = Enum.Alignment.End
    self.Count.TextAlignV = Enum.Alignment.End

    button.StateChanged:Connect(function(state) self:UpdateHighlight(state) end)

    return self
end

function ItemSlot:UpdateHighlight(state)
    local highlighted = state.Hovered or state.Focused

    if highlighted ~= self.Active or self.Hovered ~= state.Hovered then
        self.Active = highlighted
        self.Hovered = state.Hovered
        self.Highlighted:Fire(highlighted, if state.Hovered then nil else self.Root)
    end
end

function ItemSlot:SetItem(item, info, count, pending)
    if self.Active and self.Item ~= item then
        self.Highlighted:Fire(false)
    end

    self.Item = item
    self.Content.Visible = true
    self.Shadow.Source = info.Icon
    self.Icon.Source = info.Icon
    self.Count.Text = if count > 1 then tostring(count) else ''

    local equipped = item.EquippedSlot ~= nil

    local inset = if pending and not info.Enchanted then -2 / 44 else 0
    self.Decoration.Position = LayoutVector.new(inset, 0, inset, 0)

    if pending then
        self.Decoration.Source = if info.Enchanted then ItemFrames.MagicBarter else ItemFrames.Barter
    elseif info.Enchanted then
        self.Decoration.Source = if equipped then ItemFrames.MagicEquipped else ItemFrames.Magic
    else
        self.Decoration.Source = if equipped then ItemFrames.Equipped else nil
    end

    if self.Active then
        self.Highlighted:Fire(true, if self.Hovered then nil else self.Root)
    end
end

return table.freeze({new = ItemSlot.new, Side = side})
