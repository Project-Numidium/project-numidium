local ArmorType = Numidium.Morrowind.Enum.ArmorType
local GameSettings = Numidium.Morrowind.Records.GameSettings
local ItemProperties = {}

local gold = {
    gold_001 = true,
    gold_005 = true,
    gold_010 = true,
    gold_025 = true,
    gold_100 = true,
}

local armorWeights = {
    [ArmorType.Helmet] = 'iHelmWeight',
    [ArmorType.Cuirass] = 'iCuirassWeight',
    [ArmorType.LeftPauldron] = 'iPauldronWeight',
    [ArmorType.RightPauldron] = 'iPauldronWeight',
    [ArmorType.Greaves] = 'iGreavesWeight',
    [ArmorType.Boots] = 'iBootsWeight',
    [ArmorType.LeftGauntlet] = 'iGauntletWeight',
    [ArmorType.RightGauntlet] = 'iGauntletWeight',
    [ArmorType.Shield] = 'iShieldWeight',
    [ArmorType.LeftBracer] = 'iGauntletWeight',
    [ArmorType.RightBracer] = 'iGauntletWeight',
}

function ItemProperties.GetCondition(item)
    local record = item.Record
    local weaponType = Numidium.Morrowind.Enum.WeaponType

    if not record or (record.ClassName == 'WeaponRecord' and record.Type >= weaponType.MarksmanThrown) then
        return nil
    end

    local maximum = record.Uses or record.Health

    if maximum then
        return if item.Condition < 0 then maximum else item.Condition, maximum
    end
end

function ItemProperties.IsGold(record)
    return gold[string.lower(record.RecordId)] == true
end

function ItemProperties.GetArmorClass(record)
    local setting = armorWeights[record.Type]
    local base = setting and GameSettings:Get(setting)
    local light = GameSettings:Get('fLightMaxMod')
    local medium = GameSettings:Get('fMedMaxMod')

    if base and light and medium then
        local weight = math.floor(base.Value)
        local epsilon = 0.0005

        if record.Weight <= weight * light.Value + epsilon then
            return 'Light'
        elseif record.Weight <= weight * medium.Value + epsilon then
            return 'Medium'
        end
    end

    return 'Heavy'
end

return table.freeze(ItemProperties)
