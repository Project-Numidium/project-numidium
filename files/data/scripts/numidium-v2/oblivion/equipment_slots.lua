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

return {Names = table.freeze(names), Primary = Slot, Coverage = Coverage}
