local Services = Numidium.Services
local Combat = Services.CombatService
local Records = Numidium.Morrowind.Records
local Enum = Numidium.Morrowind.Enum
local EquipmentSlot = require('scripts.numidium-v2.morrowind.ui.hud.equipment_slot')
local Rules = require('scripts.numidium-v2.morrowind.magic_rules')

local Magic = {}
Magic.__index = Magic

local function SpellIcon(spell)
    local first = spell.Effects[1]
    local effect = first and Records.MagicEffects:Get(first.EffectId)

    if not effect or not effect.Icon then
        return ''
    end

    local icon = Services.InventoryViewService:ResolveIcon(effect.Icon)
    local large = string.gsub(icon, '([^/]+)$', 'b_%1')

    return if Services.VFSService.FileExists(large) then large else icon
end

function Magic.new(parent, tooltip, view, selection)
    local self = setmetatable({}, Magic)
    self.Slot = EquipmentSlot.new(parent, 'Magic')
    self.Root = self.Slot.Root
    self.Selection = selection
    self.View = view
    self.Tooltip = tooltip

    tooltip:Bind(self.Root, function() self:ShowTooltip() end)
    Combat.SelectedMagicChanged:Connect(function() self.Dirty = true end)

    return self
end

function Magic:ShowTooltip()
    if self.Item and self.Item.IsValid then
        self.View:RenderItem(self.Item, false)
    elseif self.Spell then
        self.View:RenderSpell(self.Spell)
    else
        self.Tooltip:Hide()
    end
end

function Magic:Refresh(actor)
    local id, isItem = Combat:GetSelectedMagic()
    local item, spell

    if id and isItem then
        item = Services.WorldService:GetObjectById(id)

        if not item or item.Parent ~= actor.Inventory or not item.Record or not item.Record.Enchantment then
            item = nil
        end
    elseif id then
        spell = Records.Spells:Get(id)
    end

    if id and not item and not spell then
        Combat:SelectMagic(nil)
        id = nil
    end

    if self.Tooltip.Hovered == self.Root then
        self.Tooltip:Hide()
    end

    if self.Actor == actor and self.Id ~= id and self.Root.Visible then
        local name = (item and item.Name) or (spell and spell.Name)
        self.Selection:Show(name or Services.L10NService:GetGameString('sNone', 'None'))
    end

    self.Actor = actor
    self.Id = id
    self.Item = item
    self.ItemRevision = nil
    self.Spell = spell
    self.Dirty = false
    self.RefreshIn = 0

    if item then
        self.Slot:SetIcon(Services.InventoryViewService:ResolveIcon(item.Record.Icon), true)
    elseif spell then
        self.Slot:SetIcon(SpellIcon(spell))
    else
        self.Slot:SetIcon('')
        self.Slot.Status:SetValue(0, 1)
    end
end

function Magic:Update(actor, dt)
    if self.Dirty or self.Actor ~= actor or (self.Item and (not self.Item.IsValid or self.Item.Parent ~= actor.Inventory)) then
        self:Refresh(actor)
    end

    if self.Item then
        if self.ItemRevision == self.Item.Revision then
            return
        end

        self.ItemRevision = self.Item.Revision
        local enchantment = self.Item.Record.Enchantment

        if enchantment.Type == Enum.EnchantmentType.CastOnce then
            self.Slot.Status:SetValue(1, 1)
        else
            self.Slot.Status:SetValue(Rules.ItemCharge(Records, enchantment, self.Item.Charge))
        end
    elseif self.Spell then
        self.RefreshIn -= dt

        if self.RefreshIn > 0 then
            return
        end

        self.RefreshIn = 0.1

        if self.Spell.Type == Enum.SpellType.Power then
            local uses = actor.Morrowind.PowerUses or {}
            local used = uses[string.lower(self.Id)]
            local available = Rules.PowerAvailable(used, Services.TimeService:GetTime())

            self.Slot.Status:SetValue(if available then 1 else 0, 1)
        else
            local _, chance = Rules.CastChance(Records, actor, self.Spell)
            self.Slot.Status:SetValue(math.floor(chance), 100)
        end
    end
end

return table.freeze(Magic)
