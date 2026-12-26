local Equipment = {}

local armorSlots = {
    "Helmet", "Cuirass", "LeftPauldron", "RightPauldron", "Greaves", "Boots",
    "LeftGauntlet", "RightGauntlet", "CarriedLeft", "LeftGauntlet", "RightGauntlet",
}
local clothingSlots = {
    "Pants", "Boots", "Shirt", "Belt", "Robe", "RightGauntlet", "LeftGauntlet", "Skirt", "LeftRing", "Amulet",
}

function Equipment.PreferredSlot(equipment, slots)
    for _, slot in slots do
        if not equipment:GetRecord(slot) then
            return slot
        end
    end

    return slots[1]
end

function Equipment.GetSlots(item, enum)
    local record = item.Record
    local itemType = record and record.Type

    if item:IsA("Weapon") then
        if itemType == enum.WeaponType.Arrow or itemType == enum.WeaponType.Bolt then
            return {"Ammunition"}
        end

        return {"CarriedRight"}
    elseif item:IsA("Armor") and itemType then
        return {armorSlots[itemType + 1]}
    elseif item:IsA("Clothing") and itemType then
        if itemType == enum.ClothingType.Ring then
            return {"LeftRing", "RightRing"}
        end

        return {clothingSlots[itemType + 1]}
    elseif item:IsA("Light") then
        return {"CarriedLeft"}
    elseif item:IsA("Lockpick") or item:IsA("Probe") then
        return {"CarriedRight"}
    end

    return {}
end

return Equipment
