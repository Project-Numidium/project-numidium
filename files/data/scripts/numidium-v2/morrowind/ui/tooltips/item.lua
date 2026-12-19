local Services = Numidium.Services
local L10NService = Services.L10NService
local Translate = L10NService.GetContext('Interface')
local gameplay = Services.SettingsService.Gameplay
local Records = Numidium.Morrowind.Records
local weaponType = Numidium.Morrowind.Enum.WeaponType
local ItemProperties = require('scripts.numidium-v2.morrowind.item_properties')
local Description = require('scripts.numidium-v2.morrowind.ui.tooltips.description')
local Magic = require('scripts.numidium-v2.morrowind.ui.tooltips.magic')

local weaponSkills = {
    [weaponType.ShortBladeOneHand] = 'Short Blade',
    [weaponType.LongBladeOneHand] = 'Long Blade',
    [weaponType.LongBladeTwoHand] = 'Long Blade',
    [weaponType.BluntOneHand] = 'Blunt Weapon',
    [weaponType.BluntTwoClose] = 'Blunt Weapon',
    [weaponType.BluntTwoWide] = 'Blunt Weapon',
    [weaponType.SpearTwoWide] = 'Spear',
    [weaponType.AxeOneHand] = 'Axe',
    [weaponType.AxeTwoHand] = 'Axe',
}

local twoHanded = {
    [weaponType.LongBladeTwoHand] = true,
    [weaponType.BluntTwoClose] = true,
    [weaponType.BluntTwoWide] = true,
    [weaponType.SpearTwoWide] = true,
    [weaponType.AxeTwoHand] = true,
}

local unitsPerFoot = 64 / 3
local Item = {}

local function AddCondition(description, item, record)
    if record.Health and record.Health > 0 then
        local condition = if item.Condition < 0 then record.Health else item.Condition
        description:Field('sCondition', 'Condition', condition .. '/' .. record.Health)
    end
end

local function Damage(values, multiplier)
    local scale = multiplier or 1
    return (values[1] * scale) .. ' - ' .. (values[2] * scale)
end

local function AddWeapon(description, item, record)
    local kind = record.Type
    local ammo = kind == weaponType.Arrow or kind == weaponType.Bolt
    local melee = weaponSkills[kind]

    if ammo and not gameplay.ShowProjectileDamage then
        return
    end

    local skill = melee or 'Marksman'
    local text = L10NService:GetGameString('sSkill' .. string.gsub(skill, ' ', ''), skill)

    if melee then
        local hands = if twoHanded[kind] then L10NService:GetGameString('sTwoHanded', 'Two Handed')
            else L10NService:GetGameString('sOneHanded', 'One Handed')
        text ..= ', ' .. hands
    end

    description:Field('sType', 'Type', text)

    if melee then
        description:Field('sChop', 'Chop', Damage(record.Chop))
        description:Field('sSlash', 'Slash', Damage(record.Slash))
        description:Field('sThrust', 'Thrust', Damage(record.Thrust))
    else
        local multiplier = if kind == weaponType.MarksmanThrown then 2 else 1
        description:Field('sAttack', 'Attack', Damage(record.Chop, multiplier))
    end

    if ammo then
        return
    end

    if kind ~= weaponType.MarksmanThrown then
        AddCondition(description, item, record)
    end

    if gameplay.ShowMeleeInfo then
        if melee then
            local setting = Records.GameSettings:Get('fCombatDistance')
            local feet = (if setting then setting.Value else 128) * record.Reach / unitsPerFoot

            description:Field('sRange', 'Range', string.format('%g ', feet) .. L10NService:GetGameString('sFeet', 'ft'))
        end

        description:Field('sAttributeSpeed', 'Speed', string.format('%g%%', record.Speed * 100))
    end
end

local function AddArmor(description, item, record, skills)
    local class = ItemProperties.GetArmorClass(record)
    local skill = skills and skills[class .. 'Armor']
    local base = Records.GameSettings:Get('iBaseArmorSkill')
    local rating = record.Armor

    if item.Weight > 0 and skill and skill.Modified and base and base.Value > 0 then
        rating *= skill.Modified / base.Value
    end

    description:Field('sArmorRating', 'Armor Rating', math.floor(rating))
    AddCondition(description, item, record)

    local weight = string.format('%g', item.Weight)
    description:Field('sWeight', 'Weight', weight .. ' (' .. L10NService:GetGameString('s' .. class, class) .. ')')
end

local durationUnits = {
    {31536000, 'Year'}, {2592000, 'Month'}, {86400, 'Day'},
    {3600, 'Hour'}, {60, 'Minute'}, {1, 'Second'},
}

local function Duration(seconds)
    local parts = {}

    for _, unit in durationUnits do
        local count = math.floor(seconds / unit[1])
        seconds %= unit[1]

        if count > 0 or (unit[1] == 1 and #parts == 0) then
            local key = string.lower(unit[2]) .. 's'
            table.insert(parts, Translate('Duration' .. unit[2], {[key] = count}))

            if #parts == 2 then
                break
            end
        end
    end

    return table.concat(parts)
end

local function GetTitle(item, gold)
    local count = if gold then item.Count * item.Record.Value else item.Count
    local title = item.Name

    if count > 1 or gold then
        title ..= ' (' .. count .. ')'
    end

    if item.Soul ~= '' then
        local soul = Records.Creatures:Get(item.Soul)
        title ..= ' (' .. (if soul then soul.Name else item.Soul) .. ')'
    end

    return title
end

function Item.Describe(item, skills, showIcon)
    local record = item.Record

    if not record then
        return Description.new(item.Name)
    end

    local kind = record.ClassName
    local gold = kind == 'MiscellaneousRecord' and ItemProperties.IsGold(record)
    local description = Description.new(GetTitle(item, gold))
    local value = record.Value

    if showIcon and record.Icon and record.Icon ~= '' then
        description.Icon = Services.InventoryViewService:ResolveIcon(record.Icon)
    end

    if kind == 'WeaponRecord' then
        AddWeapon(description, item, record)
    elseif kind == 'ArmorRecord' then
        AddArmor(description, item, record, skills)
    elseif kind == 'IngredientRecord' or kind == 'PotionRecord' then
        value = Magic.AddAlchemy(description, record, skills)
    elseif kind == 'LightRecord' and gameplay.ShowEffectDuration and record.Time >= 0 then
        description:Field('sDuration', 'Duration', Duration(record.Time))
    elseif record.Quality then
        if record.Uses then
            description:Field('sUses', 'Uses', if item.Condition >= 0 then item.Condition else record.Uses)
        end

        description:Field('sQuality', 'Quality', string.format('%g', record.Quality))
    end

    if kind ~= 'ArmorRecord' and (item.Weight ~= 0 or kind == 'PotionRecord') then
        description:Field('sWeight', 'Weight', string.format('%g', item.Weight))
    end

    if value and value ~= 0 and not gold and not record.IsKey then
        description:Field('sValue', 'Value', value)
    end

    local enchantment = record.Enchantment

    if enchantment then
        Magic.AddEnchantment(description, enchantment, item.Charge)
    end

    return description
end

return table.freeze(Item)
