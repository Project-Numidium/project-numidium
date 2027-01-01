-- Server-only. The stack owns the selected slot. Coverage can span multiple slots.
local LookupRecord = ...
local handlers = {}
local function RegisterHandler(_, handler)
    table.insert(handlers, handler)
end

local function Decide(actor, action, item, destination, slot, count)
    local record = item.Record
    if action == 'Open' or action == 'CheckAccess' then
        if not item:IsA('Container') or item.Locked or item.IsDisabled then
            return false
        end
    elseif not record or not record.ItemType then
        return false
    elseif action == 'Use' then
        if count ~= 1 or item.Parent ~= actor.Inventory or not EquipmentSlots.CanUse(actor, record, LookupRecord) then
            return false
        end
    elseif action == 'Equip' or action == 'Unequip' then
        if EquipmentSlots.Primary(record) ~= slot or (action == 'Equip' and item.EquippedSlot) then
            return false
        end
        if action == 'Unequip' and item.IsEquipLocked then
            return false
        end
    elseif action == 'Drop' or action == 'Transfer' then
        if item.Parent == actor.Inventory and (record.QuestItem or item.IsEquipLocked) then
            return false
        end
    elseif action ~= 'Pickup' and action ~= 'TakeAll' and action ~= 'Split' and action ~= 'Merge' and action ~= 'Destroy' then
        return false
    end

    for _, handler in handlers do
        if handler(actor, action, item, destination, slot, count) == false then
            return false
        end
    end

    if action == 'Use' then
        return 'UseInPlace'
    end
    if action == 'Equip' then
        return if record.ItemType == 'AMMO' then 'Equip' else 'EquipOne'
    end
    return true
end

local function Initialize(actor, inventory)
    inventory:Resolve(actor.Inventory)
    local candidates = {}

    for _, item in actor.Inventory:GetItems() do
        local record = item.Record
        local slot = record and EquipmentSlots.Primary(record)

        if slot then
            local priority = if record:IsA('TES4WearableRecord') and record.Armor then 1 else 0
            table.insert(candidates, {Item = item, Slot = slot, Priority = priority, Id = record.RecordId})
        end
    end

    table.sort(candidates, function(a, b)
        if a.Priority ~= b.Priority then
            return a.Priority > b.Priority
        end
        return a.Id < b.Id
    end)

    -- A lower-priority starting item must never displace an earlier choice.
    local occupied = {}
    for _, item in actor.Inventory:GetItems() do
        if item.EquippedSlot then
            occupied[item.EquippedSlot] = true
            for _, slot in EquipmentSlots.Coverage(item) do
                occupied[slot] = true
            end
        end
    end

    for _, candidate in candidates do
        if occupied[candidate.Slot] then
            continue
        end

        local slots = EquipmentSlots.Coverage(candidate.Item)
        local available = true
        for _, slot in slots do
            if occupied[slot] then
                available = false
                break
            end
        end

        if available and inventory:Execute(actor, 'Equip', candidate.Item, candidate.Item.Count, nil, candidate.Slot) then
            occupied[candidate.Slot] = true
            for _, slot in slots do
                occupied[slot] = true
            end
        end
    end
end

local function Load(actor, weight)
    local strength = actor.Attributes.Strength or (actor.Record and actor.Record.Strength) or 40
    return math.max(0, 5 * strength), math.max(0, weight)
end

return RegisterHandler, Decide, Initialize, Load, {'Strength'}, EquipmentSlots.Coverage
