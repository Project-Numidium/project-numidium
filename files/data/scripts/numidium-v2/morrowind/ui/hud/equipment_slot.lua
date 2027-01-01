local UI = Numidium.UI
local Services = Numidium.Services
local LayoutVector = UI.LayoutVector
local Layout = require('scripts.numidium-v2.ui.layout')
local Image = require('scripts.numidium-v2.morrowind.ui.components.image')
local StatBar = require('scripts.numidium-v2.morrowind.ui.components.stat_bar')
local Textures = require('scripts.numidium-v2.morrowind.ui.components.textures')
local MessageStack = require('scripts.numidium-v2.morrowind.ui.message_stack')

local EquipmentSlot = {}
EquipmentSlot.__index = EquipmentSlot

function EquipmentSlot.new(parent, panel)
    local self = setmetatable({}, EquipmentSlot)
    self.Panel = panel
    self.Root = Layout.Column(parent, 0)
    self.Root.Name = panel .. 'Indicator'
    self.Root.Size = LayoutVector.new(0, 36, 0, 42)

    local box = UI.Morrowind.Box.new(self.Root, LayoutVector.new(0, 36, 0, 36), nil, false, true)
    local cell = Layout.Cell(box, UI.Insets.new(2, 2, 2, 2))
    local fill = LayoutVector.new(1, 0, 1, 0)
    local background = Image.new(cell, 'white', fill)
    background.ColorTint = Numidium.Colors:FromHex('#000000')

    self.Decoration = Image.new(background, '', LayoutVector.new(64 / 44, 0, 64 / 44, 0))
    self.Icon = Image.new(background, '', fill)
    self.Status = StatBar.Compact(Numidium.Colors:FromHex('#c83c1e'), 36, 6)
    self.Status.Root.Parent = self.Root

    self.Root.PointerDown:Connect(function(event) self:OnPress(event) end)
    return self
end

function EquipmentSlot:OnPress(event)
    if event.ButtonName ~= 'Left' then
        return
    end

    local player = Services.PlayerService.LocalPlayer
    local actor = player and player.Actor

    if actor and actor:GetAttribute('Werewolf') then
        MessageStack.Get():Show(Services.L10NService:GetGameString('sWerewolfRefusal', 'You cannot do that as a werewolf.'))
        return
    end

    Numidium.MorrowindServices.InventoryViewService:ToggleVisible(self.Panel)
end

function EquipmentSlot:SetIcon(path, enchanted)
    self.Decoration.Source = if enchanted then Textures.ItemFrames.Magic else ''
    self.Icon.Source = path
end

return table.freeze(EquipmentSlot)
