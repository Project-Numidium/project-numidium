local Services = Numidium.Services
local SoundService = Services.SoundService
local Enum = Numidium.Morrowind.Enum
local ItemProperties = require('scripts.numidium-v2.morrowind.item_properties')
local WeaponType = Enum.WeaponType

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

local ItemSounds = {}

local function GetSoundFamily(record)
    if not record then
        return nil
    end

    local class = record.ClassName

    if class == 'WeaponRecord' then
        return weaponSounds[record.Type]
    elseif class == 'ArmorRecord' then
        return 'Item Armor ' .. ItemProperties.GetArmorClass(record)
    elseif class == 'ClothingRecord' and record.Type == Enum.ClothingType.Ring then
        return 'Item Ring'
    elseif class == 'MiscellaneousRecord' and ItemProperties.IsGold(record) then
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
