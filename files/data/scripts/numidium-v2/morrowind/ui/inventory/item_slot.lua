local UI = Numidium.UI
local LayoutVector = UI.LayoutVector
local Enum = Numidium.Enum
local Button = require('scripts.numidium-v2.ui.components.button')
local Signal = require('scripts.numidium-v2.signal')
local Image = require('scripts.numidium-v2.morrowind.ui.components.image')
local ItemFrames = require('scripts.numidium-v2.morrowind.ui.components.textures').ItemFrames
local fill = LayoutVector.new(1, 0, 1, 0)

local ItemSlot = {}
ItemSlot.__index = ItemSlot

function ItemSlot.new()
    local self = setmetatable({}, ItemSlot)
    local button = Button.new()

    self.Root = button.Root
    self.Root.Name = 'ItemSlot'
    self.Root.Size = LayoutVector.new(0, 40, 0, 40)
    self.Root.Padding = UI.Insets.new(2, 2, 2, 2)
    self.Activated = button.Activated
    self.Highlighted = Signal.new()

    -- The frame uses the upper-left 44 pixels of a 64-pixel texture.
    local clip = UI.Frame.new()
    clip.Size = fill
    clip.Parent = self.Root

    self.Decoration = Image.new(clip, '', LayoutVector.new(64 / 44, 0, 64 / 44, 0))
    self.Icon = Image.new(self.Root, '', LayoutVector.new(1, -4, 1, -4))
    self.Icon.Position = LayoutVector.new(0, 2, 0, 2)

    self.Count = UI.Morrowind.Label.new(self.Root, '', fill)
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

function ItemSlot:SetItem(item, info)
    if self.Active and self.Item ~= item then
        self.Highlighted:Fire(false)
    end

    self.Item = item
    self.Icon.Source = info.Icon
    self.Count.Text = if item.Count > 1 then tostring(item.Count) else ''

    local equipped = item.EquippedSlot ~= nil

    if info.Enchanted then
        self.Decoration.Source = if equipped then ItemFrames.MagicEquipped else ItemFrames.Magic
    else
        self.Decoration.Source = if equipped then ItemFrames.Equipped else nil
    end

    if self.Active then
        self.Highlighted:Fire(true, if self.Hovered then nil else self.Root)
    end
end

return table.freeze({new = ItemSlot.new})
