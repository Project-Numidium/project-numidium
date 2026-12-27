-- Temporary objects belong to the active effect. Keep only stable IDs in saved mechanics.
local Effects = {}
Effects.__index = Effects

local summonNames = {
    SummonBonewalker = 'LeastBonewalker',
    SummonWolf = 'Creature01',
    SummonBear = 'Creature02',
    SummonBonewolf = 'Creature03',
}
local armor = {'Cuirass', 'CarriedLeft', 'Helmet', 'Greaves', 'Boots', 'LeftPauldron', 'RightPauldron',
    'LeftGauntlet', 'RightGauntlet'}

function Effects.new(combat)
    local self = setmetatable({}, Effects)
    self.Combat = combat
    self.Records = combat.Magic.Records
    self.Native = combat.Native
    self.PendingRemoval = {}

    return self
end

function Effects:SummonRecord(id)
    local name = summonNames[id] or id:match('^Summon(.+)')
    local setting = self.Records.GameSettings:Get('sMagic' .. name .. 'ID')

    return setting and self.Records.Creatures:Get(setting.Value)
end

function Effects:BoundRecord(id)
    local name = if id == 'BoundGloves' then 'BoundRightGauntlet' else id
    local setting = self.Records.GameSettings:Get('sMagic' .. name .. 'ID')

    if setting then
        return self.Records.Weapons:Get(setting.Value) or self.Records.Armor:Get(setting.Value)
    end

    return nil
end

function Effects:Bind(actor, effect, id, prefix)
    local record = self:BoundRecord(id)
    local existing = {}

    if not record or not actor.Inventory then
        return false
    end

    for _, item in actor.Inventory:GetItems() do
        existing[item.Id] = true
    end

    if not self.Native.Inventory:Execute(actor, 'Create', record.RecordId, 1) then
        return false
    end

    for _, item in actor.Inventory:GetItems() do
        if not existing[item.Id] and self.Native.RecordId(item) == record.RecordId then
            local slot = self.Native.Equipment.GetSlots(item, self.Native.Enum)[1]
            local previous = slot and actor.Equipment:GetItem(slot)

            if not slot or not self.Combat.AI.Weapons:SetSlot(actor, slot, item) then
                self.Native.Inventory:Execute(actor, 'Destroy', item, 1)
                return false
            end

            effect[prefix .. 'Slot'] = slot
            effect[prefix .. 'Item'] = item.Id
            effect[prefix .. 'Previous'] = previous and previous.Id
            item:SetAttribute('Bound', true)
            return true
        end
    end

    return false
end

function Effects:Unbind(actor, effect, prefix)
    local itemId = effect[prefix .. 'Item']

    if not itemId or not actor.Inventory then
        return
    end

    local previous
    local restore = false

    for _, item in actor.Inventory:GetItems() do
        if item.Id == itemId then
            restore = item.EquippedSlot == effect[prefix .. 'Slot']
            if restore then
                self.Combat.AI.Weapons:SetSlot(actor, item.EquippedSlot, nil)
            end

            self.Native.Inventory:Execute(actor, 'Destroy', item, 1)
        elseif item.Id == effect[prefix .. 'Previous'] then
            previous = item
        end
    end

    if restore and previous then
        self.Native.Inventory:Execute(actor, 'Equip', previous, nil, nil, effect[prefix .. 'Slot'])
    end
end

function Effects:FindEquipment(actor, id)
    if id == 'DisintegrateWeapon' then
        local weapon = actor.Equipment:GetItem('CarriedRight')
        return if weapon and weapon:IsA('Weapon') and weapon.Condition > 0 then weapon else nil
    end

    for _, slot in armor do
        local item = actor.Equipment:GetItem(slot)

        if item and item:IsA('Armor') and item.Condition > 0 then
            return item
        end
    end

    return nil
end

function Effects:Wear(actor, effect, seconds)
    local item = self:FindEquipment(actor, effect.Id)
    local wear = (effect.Fraction or 0) + effect.Power * seconds

    if item and wear >= 1 then
        self.Native.Spend(item, math.floor(wear), 0, false)
    end

    effect.Fraction = wear % 1
end

function Effects:Apply(actor, effect)
    if effect.Id == 'DrainHealth' then
        -- Vitals already include the drain on reload. Remember only what can be restored.
        if effect.Drained == nil then
            local caster = self.Combat.ById[effect.Caster]
            effect.Drained = self.Combat:ApplyDamage(actor, effect.Power, caster, true)
        end
    elseif effect.Id:match('^Summon') then
        local record = self:SummonRecord(effect.Id)

        if not record then
            return false
        end

        local position = actor.Position + actor.Transform.ForwardVector * (actor.CollisionRadius + 64)
        local simulation = self.Combat.Simulation
        local ally = simulation:Spawn(actor.Parent, record.RecordId, position)

        simulation:SetPackage(ally, 'Follow', actor, nil, 128)
        ally:SetAttribute('Summoner', self.Native.Identity(actor))
        ally:SetAttribute('Respawns', false)
        effect.Summon = self.Native.Identity(ally)
        self.Combat.ById[effect.Summon] = ally
    elseif effect.Id:match('^Bound') then
        if not self:Bind(actor, effect, effect.Id, 'Bound') then
            return false
        end

        if effect.Id == 'BoundGloves' and not self:Bind(actor, effect, 'BoundLeftGauntlet', 'Left') then
            self:Unbind(actor, effect, 'Bound')
            return false
        end
    elseif effect.Id == 'DisintegrateWeapon' or effect.Id == 'DisintegrateArmor' then
        effect.Wear = true
    else
        effect.Modifier = true
        self.Combat.Magic:Modify(actor, effect, 1)
    end

    return true
end

function Effects:Remove(actor, effect)
    if effect.Drained then
        if effect.Drained > 0 and not actor:GetAttribute('Dead') then
            self.Combat:Change(actor, 'Health', effect.Drained)
        end
    elseif effect.Summon then
        local ally = self.Combat.ById[effect.Summon]

        if ally and ally.IsValid and ally:GetAttribute('Summoner') == self.Native.Identity(actor) then
            self.PendingRemoval[ally] = true
        end
    elseif effect.BoundItem then
        self:Unbind(actor, effect, 'Bound')
        self:Unbind(actor, effect, 'Left')
    elseif effect.Modifier then
        self.Combat.Magic:Modify(actor, effect, -1)
    end
end

-- Never invalidate an actor while attacks or area effects are traversing the active list.
function Effects:Flush()
    for ally in self.PendingRemoval do
        if ally.IsValid then
            self.Combat.Attacks:Cancel(ally)
            self.Combat.Engaged[ally] = nil
            self.Combat.Simulation:Destroy(ally)
        end
    end

    table.clear(self.PendingRemoval)
end

return Effects
