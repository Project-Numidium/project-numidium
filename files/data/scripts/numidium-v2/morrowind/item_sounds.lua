local Services = Numidium.Services
local SoundService = Services.SoundService
local Enum = Numidium.Morrowind.Enum
local ArmorType = Enum.ArmorType
local WeaponType = Enum.WeaponType
local GameSettings = Numidium.Morrowind.Records.GameSettings

local itemSounds = {
    ApparatusRecord = 'Item Apparatus',
    BookRecord = 'Item Book',
    ClothingRecord = 'Item Clothes',
    IngredientRecord = 'Item Ingredient',
    LightRecord = 'Item Misc',
    LockpickRecord = 'Item Lockpick',
    MiscellaneousRecord = 'Item Misc',
    PotionRecord = 'Item Potion',
    ProbeRecord = 'Item Probe',
    RepairRecord = 'Item Repair',
}

local gold = {
    gold_001 = true,
    gold_005 = true,
    gold_010 = true,
    gold_025 = true,
    gold_100 = true,
}

local weaponSounds = {
    [WeaponType.ShortBladeOneHand] = 'Item Weapon Shortblade',
    [WeaponType.LongBladeOneHand] = 'Item Weapon Longblade',
    [WeaponType.LongBladeTwoHand] = 'Item Weapon Longblade',
    [WeaponType.BluntOneHand] = 'Item Weapon Blunt',
    [WeaponType.BluntTwoClose] = 'Item Weapon Blunt',
    [WeaponType.BluntTwoWide] = 'Item Weapon Blunt',
    [WeaponType.SpearTwoWide] = 'Item Weapon Spear',
    [WeaponType.AxeOneHand] = 'Item Weapon Blunt',
    [WeaponType.AxeTwoHand] = 'Item Weapon Blunt',
    [WeaponType.MarksmanBow] = 'Item Weapon Bow',
    [WeaponType.MarksmanCrossbow] = 'Item Weapon Crossbow',
    [WeaponType.MarksmanThrown] = 'Item Weapon Blunt',
    [WeaponType.Arrow] = 'Item Ammo',
    [WeaponType.Bolt] = 'Item Ammo',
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

local ItemSounds = {}

local function GetArmorSound(record)
    local setting = armorWeights[record.Type]
    local base = setting and GameSettings:Get(setting)
    local light = GameSettings:Get('fLightMaxMod')
    local medium = GameSettings:Get('fMedMaxMod')

    if base and light and medium then
        local weight = math.floor(base.Value)
        local epsilon = 0.0005

        if record.Weight <= weight * light.Value + epsilon then
            return 'Item Armor Light'
        elseif record.Weight <= weight * medium.Value + epsilon then
            return 'Item Armor Medium'
        end
    end

    return 'Item Armor Heavy'
end

local function GetSoundFamily(record)
    if not record then
        return nil
    end

    local class = record.ClassName

    if class == 'WeaponRecord' then
        return weaponSounds[record.Type]
    elseif class == 'ArmorRecord' then
        return GetArmorSound(record)
    elseif class == 'ClothingRecord' and record.Type == Enum.ClothingType.Ring then
        return 'Item Ring'
    elseif class == 'MiscellaneousRecord' and gold[string.lower(record.RecordId)] then
        return 'Item Gold'
    end

    return itemSounds[class]
end

function ItemSounds.GetPickupSound(record)
    local family = GetSoundFamily(record)

    return family and family .. ' Up'
end

function ItemSounds.GetDropSound(record)
    local family = GetSoundFamily(record)

    return family and family .. ' Down'
end

function ItemSounds.PlayPickup(record)
    local sound = ItemSounds.GetPickupSound(record)

    if sound then
        SoundService.playSound(sound)
    end
end

function ItemSounds.PlayDrop(record)
    local sound = ItemSounds.GetDropSound(record)

    if sound then
        SoundService.playSound(sound)
    end
end

function ItemSounds.OnTransaction(event, dragging)
    -- Take All plays one sound for the first stack.
    local record = event.Items[1].Record
    local action = event.Action
    local actor = Services.PlayerService.LocalPlayer.Actor

    if not actor or not record then
        return
    end

    if event.ActorId ~= actor.Id then
        if action ~= 'Pickup' and action ~= 'Drop' then
            return
        end

        local sound = if action == 'Pickup' then ItemSounds.GetPickupSound(record) else ItemSounds.GetDropSound(record)

        if sound then
            SoundService:PlaySoundAt(sound, event.Position)
        end

        return
    end

    if action == 'Pickup' or action == 'TakeAll' or (action == 'Transfer' and event.Acquired and not dragging) then
        ItemSounds.PlayPickup(record)
    elseif action == 'Drop' or action == 'Transfer' then
        ItemSounds.PlayDrop(record)
    elseif action == 'Equip' and not dragging then
        ItemSounds.PlayPickup(record)
    elseif action == 'Unequip' and not dragging then
        ItemSounds.PlayDrop(record)
    end
end

return table.freeze(ItemSounds)
