local names = {'Head', 'Hair', 'UpperBody', 'LowerBody', 'Hands', 'Feet', 'RightRing', 'LeftRing',
    'Amulet', 'CarriedRight', 'BackWeapon', 'SideWeapon', 'Quiver', 'CarriedLeft', 'Torch', 'Tail'}

local function Slot(record)
    if record:IsA('TES4WeaponRecord') then
        return 'CarriedRight'
    elseif record.ItemType == 'AMMO' then
        return 'Quiver'
    elseif record.ItemType == 'LIGH' then
        return 'Torch'
    elseif record:IsA('TES4WearableRecord') then
        for index, name in names do
            if bit32.btest(record.Slots, bit32.lshift(1, index - 1)) then
                return name
            end
        end
    end

    return nil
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

-- Slotless items can run OnEquip on use. A script containing only OnAdd
-- (or OnEquip for another reference) must not give the player a Use action.
local function CanUse(actor, record, lookupRecord)
    if not record.ScriptId or Slot(record) then
        return false
    end
    local script = lookupRecord(record.ScriptId)
    if not script or not script.Events then
        return false
    end
    local receiver = if actor.Id:sub(1, 6) == 'actor:' then 'oblivion.esm:0x14' else actor.ReferenceId
    for _, block in script.Events do
        if block.Name == 'OnEquip' then
            local operand = block.Filter and script.Operands and script.Operands[block.Filter]
            if not block.Filter or (operand and operand.Id and operand.Id == receiver) then
                return true
            end
        end
    end
    return false
end

return {Names = table.freeze(names), Primary = Slot, Coverage = Coverage, CanUse = CanUse}
