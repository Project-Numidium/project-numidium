local Services = Numidium.Services
local Records = Numidium.Morrowind.Records
local Enum = Numidium.Morrowind.Enum
local L10NService = Services.L10NService
local Description = require('scripts.numidium-v2.morrowind.ui.tooltips.description')

local enchantType = Enum.EnchantmentType
local castNames = {
    [enchantType.CastOnce] = {'sItemCastOnce', 'Cast Once'},
    [enchantType.WhenStrikes] = {'sItemCastWhenStrikes', 'Cast When Strikes'},
    [enchantType.WhenUsed] = {'sItemCastWhenUsed', 'Cast When Used'},
    [enchantType.ConstantEffect] = {'sItemCastConstant', 'Constant Effect'},
}

local ranges = {
    [Enum.EffectRange.Self] = 'Self',
    [Enum.EffectRange.Touch] = 'Touch',
    [Enum.EffectRange.Target] = 'Target',
}

local flags = {TargetSkill = 1, TargetAttribute = 2, NoDuration = 4, NoMagnitude = 8, AppliedOnce = 0x1000}
local Magic = {}

local function Setting(key, fallback)
    local setting = Records.GameSettings:Get(key)
    return if setting then setting.Value else fallback
end

local function GetEffectName(effect, record)
    local name = L10NService:GetGameString(record.NameSetting, effect.EffectId)
    local attribute = bit32.btest(record.Flags, flags.TargetAttribute)
    local skill = bit32.btest(record.Flags, flags.TargetSkill)

    if not attribute and not skill then
        return name
    end

    local id = if attribute then effect.AttributeId else effect.SkillId
    local stats = if attribute then Services.MorrowindCharacterService:GetAttributes()
        else Services.MorrowindCharacterService:GetSkills()

    for _, stat in stats do
        if string.lower(stat.Id) == string.lower(id) then
            local verb = string.match(record.NameSetting, '^sEffect(%a+)Attribute$')
                or string.match(record.NameSetting, '^sEffect(%a+)Skill$')

            if verb then
                name = L10NService:GetGameString('s' .. verb, name)
            end

            return name .. ' ' .. stat.Name
        end
    end

    return name
end

local function DescribeEffect(effect, noTarget)
    local record = Records.MagicEffects:Get(effect.EffectId)

    if not record then
        return {Unknown = true}
    end

    return {
        Name = GetEffectName(effect, record),
        Icon = Services.InventoryViewService:ResolveIcon(record.Icon),
        MagnitudeUnit = record.MagnitudeUnit,
        MinMagnitude = effect.Min or 0,
        MaxMagnitude = effect.Max or 0,
        Duration = effect.Duration or 0,
        Area = effect.Area or 0,
        Range = ranges[effect.Range] or 'Self',
        NoDuration = bit32.btest(record.Flags, flags.NoDuration),
        AppliedOnce = bit32.btest(record.Flags, flags.AppliedOnce),
        NoTarget = noTarget,
    }
end

-- TES3 uses different minima for school selection, autocalculated potions and enchantments.
local function EffectCost(effect, record, purpose)
    local magnitude = ((effect.Min or 0) + (effect.Max or 0)) / 2
    local duration = effect.Duration or 0
    local area = effect.Area or 0
    local multiplier = Setting('fEffectCostMult', 1)

    if purpose ~= 'School' then
        if bit32.btest(record.Flags, flags.NoMagnitude) then
            magnitude = 1
        end

        if bit32.btest(record.Flags, flags.NoDuration) then
            duration = 1
        end
    end

    if not bit32.btest(record.Flags, flags.AppliedOnce) then
        duration = math.max(1, duration)
    end

    if purpose == 'Potion' then
        area = math.max(1, area)
        multiplier = Setting('iAlchemyMod', 1)
    end

    local range = if effect.Range == Enum.EffectRange.Target then 1.5 else 1
    return (0.1 * magnitude * duration + 0.05 * area) * record.BaseCost * multiplier * range
end

local function TotalCost(effects, purpose)
    local total = 0

    for _, effect in effects do
        local record = Records.MagicEffects:Get(effect.EffectId)

        if record then
            total += math.max(0, EffectCost(effect, record, purpose))
        end
    end

    return math.round(total)
end

function Magic.AddEnchantment(description, enchantment, charge)
    local kind = enchantment.Type
    local cast = castNames[kind]

    if cast then
        description:Line(L10NService:GetGameString(cast[1], cast[2]))
    end

    description.Constant = kind == enchantType.ConstantEffect

    for _, effect in enchantment.Effects do
        table.insert(description.Effects, DescribeEffect(effect, false))
    end

    if kind == enchantType.WhenUsed or kind == enchantType.WhenStrikes then
        local maximum = enchantment.Charge

        if bit32.btest(enchantment.Flags, 1) then
            local key = if kind == enchantType.WhenUsed then 'iMagicItemChargeUse' else 'iMagicItemChargeStrike'
            maximum = TotalCost(enchantment.Effects, 'Enchantment') * Setting(key, 1)
        end

        description.MaxCharge = maximum
        description.Charge = if charge >= 0 then math.floor(charge) else maximum
    end
end

function Magic.AddAlchemy(description, record, skills)
    local ingredient = record.ClassName == 'IngredientRecord'
    local alchemy = skills and skills.Alchemy
    local skill = if alchemy then alchemy.Modified or 0 else 0
    local threshold = Setting('fWortChanceValue', 15)

    description.Constant = ingredient

    for index, effect in record.Effects do
        local tier = if ingredient then index else math.ceil(index / 2)

        if skill >= threshold * tier then
            table.insert(description.Effects, DescribeEffect(effect, true))
        else
            table.insert(description.Effects, {Unknown = true})
        end
    end

    if record.AutoCalculate then
        return TotalCost(record.Effects, 'Potion')
    end

    return record.Value
end

local function GetSchool(spell, skills)
    if not spell or spell.Type ~= Enum.SpellType.Spell or bit32.btest(spell.Flags, 4) then
        return nil
    end

    -- A multi-school spell trains the school with the lowest effective casting chance.
    local lowest = math.huge
    local school

    for _, effect in spell.Effects do
        local record = Records.MagicEffects:Get(effect.EffectId)

        if record then
            local id = record.SchoolId
            local key = string.upper(string.sub(id, 1, 1)) .. string.lower(string.sub(id, 2))
            local skill = skills and skills[key]
            local value = if skill then skill.Modified or 0 else 0
            local chance = 2 * value - EffectCost(effect, record, 'School')

            if chance < lowest then
                lowest = chance
                school = L10NService:GetGameString('sSkill' .. key, key)
            end
        end
    end

    return school
end

-- Accept both a live SpellRecord and the character generation preview.
function Magic.DescribeSpell(spell, skills)
    local description = Description.new(spell.Name)
    local preview = type(spell.Type) == 'string'
    local record = if preview then spell.Id and Records.Spells:Get(spell.Id) else spell
    local school = GetSchool(record, skills)

    if school then
        description:Field('sSchool', 'School', school)
    end

    description.Constant = spell.Type == 'Ability' or spell.Type == Enum.SpellType.Ability

    for _, effect in spell.Effects do
        table.insert(description.Effects, if preview then effect else DescribeEffect(effect, false))
    end

    return description
end

Magic.DescribeEffect = DescribeEffect

return table.freeze(Magic)
