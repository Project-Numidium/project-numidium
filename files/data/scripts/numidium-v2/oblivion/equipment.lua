-- Server-only. The stack owns the selected slot. Coverage can span multiple slots.
local handlers = {}
local names = {'Head', 'Hair', 'UpperBody', 'LowerBody', 'Hands', 'Feet', 'RightRing', 'LeftRing',
    'Amulet', 'CarriedRight', 'BackWeapon', 'SideWeapon', 'Quiver', 'CarriedLeft', 'Torch', 'Tail'}

local function Slot(record)
    if record:IsA('TES4WeaponRecord') then
        return 'CarriedRight'
    elseif record:IsA('TES4WearableRecord') then
        for index, name in names do
            if bit32.btest(record.Slots, bit32.lshift(1, index - 1)) then
                return name
            end
        end
    end

    return nil
end

local function RegisterHandler(_, handler)
    table.insert(handlers, handler)
end

local function Decide(actor, action, item, destination, slot, count)
    if action ~= 'Equip' and action ~= 'Unequip' then
        return false
    end

    local record = item.Record
    if not record or Slot(record) ~= slot then
        return false
    end

    if action == 'Equip' and item.EquippedSlot then
        return false
    end

    for _, handler in handlers do
        if handler(actor, action, item, destination, slot, count) == false then
            return false
        end
    end

    return if action == 'Equip' then 'EquipOne' else true
end

-- Save one primary assignment. Reconstruct coverage from the winning record after restore.
local function Coverage(item)
    local record = item.Record
    local slots = {}

    if record and record:IsA('TES4WearableRecord') then
        for index, name in names do
            if bit32.btest(record.Slots, bit32.lshift(1, index - 1)) then
                table.insert(slots, name)
            end
        end
    end

    return slots
end

local function Initialize(actor, inventory)
    inventory:Resolve(actor.Inventory)
    local candidates = {}

    for _, item in actor.Inventory:GetItems() do
        local record = item.Record
        local slot = record and Slot(record)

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
            for _, slot in Coverage(item) do
                occupied[slot] = true
            end
        end
    end

    for _, candidate in candidates do
        if occupied[candidate.Slot] then
            continue
        end

        local slots = Coverage(candidate.Item)
        local available = true
        for _, slot in slots do
            if occupied[slot] then
                available = false
                break
            end
        end

        if available and inventory:Execute(actor, 'Equip', candidate.Item, 1, nil, candidate.Slot) then
            occupied[candidate.Slot] = true
            for _, slot in slots do
                occupied[slot] = true
            end
        end
    end
end

local function Load(actor, weight)
    local strength = actor:GetAttribute('Strength') or (actor.Record and actor.Record.Strength) or 40
    return math.max(0, 5 * strength), math.max(0, weight)
end

return RegisterHandler, Decide, Initialize, Load, {'Strength'}, Coverage
