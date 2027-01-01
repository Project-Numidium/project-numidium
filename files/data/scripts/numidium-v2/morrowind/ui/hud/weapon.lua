local Services = Numidium.Services
local EquipmentSlot = require('scripts.numidium-v2.morrowind.ui.hud.equipment_slot')
local ItemProperties = require('scripts.numidium-v2.morrowind.item_properties')
local Textures = require('scripts.numidium-v2.morrowind.ui.components.textures')
local Description = require('scripts.numidium-v2.morrowind.ui.tooltips.description')

local Weapon = {}
Weapon.__index = Weapon

function Weapon.new(parent, tooltip, view, selection)
    local self = setmetatable({}, Weapon)
    self.Slot = EquipmentSlot.new(parent, 'Inventory')
    self.Root = self.Slot.Root
    self.Selection = selection
    self.View = view
    self.Tooltip = tooltip
    self.HandName = Services.L10NService:GetGameString('sSkillHandtohand', 'Hand-to-hand')

    tooltip:Bind(self.Root, function() self:ShowTooltip() end)
    return self
end

function Weapon:ShowTooltip()
    if self.Item and self.Item.IsValid then
        self.View:RenderItem(self.Item, false)
    else
        local info = Description.new(self.HandName)
        info.Icon = self.Slot.Icon.Source

        self.View:Render(info)
    end
end

function Weapon:Update(actor)
    local gear = actor.Equipment
    local gearRevision = gear and gear.Revision
    local item = self.Item

    -- Keep the live stack for wear updates. Only search for it when the slot changes.
    if gear ~= self.Gear or gearRevision ~= self.GearRevision or (item and not item.IsValid) then
        item = gear and gear:GetItem('CarriedRight')
        self.Gear = gear
        self.GearRevision = gearRevision
    end

    local record = item and item.Record
    local werewolf = actor:GetAttribute('Werewolf') == true
    local revision = record and record.Revision

    if self.Item ~= item or self.Werewolf ~= werewolf or self.Revision ~= revision then
        if self.Tooltip.Hovered == self.Root then
            self.Tooltip:Hide()
        end

        if self.Actor == actor and self.Root.Visible and self.Item ~= item then
            self.Selection:Show(if record then item.Name else self.HandName)
        end

        self.Actor = actor
        self.Item = item
        self.Revision = revision
        self.Werewolf = werewolf

        if record then
            self.Slot:SetIcon(Numidium.MorrowindServices.InventoryViewService:ResolveIcon(record.Icon), record.Enchantment ~= nil)
        else
            self.Slot:SetIcon(if werewolf then Textures.WerewolfHand else Textures.HandToHand)
        end
    end

    if record then
        local current, maximum = ItemProperties.GetCondition(item)
        self.Slot.Status:SetValue(current or 1, maximum or 1)
    else
        self.Slot.Status:SetValue(0, 1)
    end
end

return table.freeze(Weapon)
