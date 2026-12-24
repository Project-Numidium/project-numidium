-- Shared by SERVER casting and crafting, CLIENT spell lists, tooltips and the HUD.
local Rules = {}

local function Setting(records, id, fallback)
    local record = records.GameSettings:Get(id)
    return if record then record.Value else fallback
end

local function Value(group, key)
    local stat = group[key]
    return if stat then stat.Modified or stat.Base or 0 else 0
end

local function Evaluate(records, spell, stats, magicSkill, enchantment)
    local school = 'Mysticism'
    local lowest = math.huge
    local total = 0
    local multiplier = Setting(records, 'fEffectCostMult', 1)

    for _, effect in spell.Effects do
        local data = records.MagicEffects:Get(effect.EffectId)

        if data then
            local id = data.SchoolId
            local key = string.upper(string.sub(id, 1, 1)) .. string.lower(string.sub(id, 2))
            local duration = effect.Duration or 0
            local magnitude = ((effect.Min or 0) + (effect.Max or 0)) / 2
            local scale = data.BaseCost * multiplier * (if effect.Range == 2 then 1.5 else 1)

            if not bit32.btest(data.Flags, 0x1000) then
                duration = math.max(1, duration)
            end

            local area = (effect.Area or 0) * 0.05
            local skill = magicSkill or (if stats then Value(stats.Skills, key) else 0)
            local difficulty = 2 * skill - scale * (0.1 * magnitude * duration + area)

            if difficulty < lowest then
                lowest = difficulty
                school = key
            end

            if bit32.btest(data.Flags, 4) then
                duration = 1
            end

            if bit32.btest(data.Flags, 8) then
                magnitude = 1
            elseif not enchantment then
                magnitude = (math.max(1, effect.Min or 0) + math.max(1, effect.Max or 0)) / 2
            end

            total += math.max(0, scale * (0.1 * magnitude * duration + area))
        end
    end

    return total, school
end

function Rules.KnowsEffect(records, skills, index, ingredient)
    local tier = if ingredient then index else math.ceil(index / 2)
    return Value(skills, 'Alchemy') >= Setting(records, 'fWortChanceValue', 15) * tier
end

local function SameEffect(left, right)
    return left.EffectId == right.EffectId and left.SkillId == right.SkillId and left.AttributeId == right.AttributeId
end

local function ContainsEffect(effects, candidate)
    for _, effect in effects do
        if SameEffect(effect, candidate) then
            return true
        end
    end

    return false
end

-- Pair order is significant, both for naming and for effects that modify later effects.
function Rules.SharedEffects(ingredients)
    local effects = {}

    for i, left in ingredients do
        for j = i + 1, #ingredients do
            for _, effect in left.Record.Effects do
                if not ContainsEffect(effects, effect) and ContainsEffect(ingredients[j].Record.Effects, effect) then
                    table.insert(effects, effect)
                end
            end
        end
    end

    return effects
end

local function ApplyTools(value, flags, qualities, apparatus)
    local harmful = bit32.btest(flags, 0x10)
    local both = not bit32.btest(flags, 0xC)
    local tool = if harmful then qualities[apparatus.Alembic] else qualities[apparatus.Retort]
    local calcinator = qualities[apparatus.Calcinator]

    if tool and calcinator then
        if harmful then
            return value / (2 * tool + 3 * calcinator)
        end

        return value + (if both then 2 * tool + calcinator else 2 / 3 * (tool + calcinator) + 0.5)
    elseif tool then
        if harmful then
            return value / (1 + tool)
        end

        return value + tool + (if both then 0 else 0.5)
    elseif calcinator then
        return value + calcinator + (if both then 0 else 0.5)
    end

    return value
end

function Rules.Brew(records, apparatus, stats, tools, ingredients)
    local matches = Rules.SharedEffects(ingredients)
    local recipe = {First = matches[1], Effects = {}, Weight = 0}
    local qualities = {}

    for _, tool in tools do
        qualities[tool.Record.Type] = tool.Record.Quality
    end

    local mortar = qualities[apparatus.MortarPestle]

    if not mortar or not recipe.First then
        return recipe
    end

    local factor = Value(stats.Skills, 'Alchemy') + 0.1 * Value(stats.Attributes, 'Intelligence')
        + 0.1 * Value(stats.Attributes, 'Luck')
    local strength = factor * mortar * Setting(records, 'fPotionStrengthMult', 1)
    local magnitudeScale = Setting(records, 'fPotionT1MagMult', 1)
    local durationScale = Setting(records, 'fPotionT1DurMult', 1)

    recipe.Factor = factor
    recipe.Value = math.clamp(math.floor(strength * Setting(records, 'iAlchemyMod', 1)), 0, 100000000)

    for _, item in ingredients do
        recipe.Weight += item.Record.Weight
    end

    recipe.Weight /= #ingredients

    for _, entry in matches do
        local effect = records.MagicEffects:Get(entry.EffectId)

        if not effect or effect.BaseCost <= 0 or magnitudeScale <= 0 or durationScale <= 0 then
            continue
        end

        local flags = effect.Flags
        local magnitude = if bit32.btest(flags, 8) then 1
            else math.round(ApplyTools(strength / magnitudeScale / effect.BaseCost, flags, qualities, apparatus))
        local duration = if bit32.btest(flags, 4) then 1
            else math.round(ApplyTools(strength / durationScale / effect.BaseCost, flags, qualities, apparatus))

        if magnitude > 0 and duration > 0 then
            table.insert(recipe.Effects, {
                EffectId = entry.EffectId,
                SkillId = entry.SkillId,
                AttributeId = entry.AttributeId,
                Duration = math.min(duration, 65535),
                Min = math.min(magnitude, 65535),
                Max = math.min(magnitude, 65535),
            })
        end
    end

    return recipe
end

function Rules.PotionValue(records, potion)
    if not potion.AutoCalculate then
        return potion.Value
    end

    local multiplier = Setting(records, 'iAlchemyMod', 1)
    local total = 0

    for _, effect in potion.Effects do
        local data = records.MagicEffects:Get(effect.EffectId)

        if data then
            local magnitude = if bit32.btest(data.Flags, 8) then 1 else ((effect.Min or 0) + (effect.Max or 0)) / 2
            local duration = if bit32.btest(data.Flags, 4) then 1 else effect.Duration or 0
            local area = math.max(1, effect.Area or 0)
            local range = if effect.Range == 2 then 1.5 else 1

            if not bit32.btest(data.Flags, 0x1000) then
                duration = math.max(1, duration)
            end

            total += math.max(0, (0.1 * magnitude * duration + 0.05 * area) * data.BaseCost * multiplier * range)
        end
    end

    return math.round(total)
end

function Rules.EnchantmentCost(records, enchantment)
    if not bit32.btest(enchantment.Flags, 1) then
        return enchantment.Cost
    end

    local total = Evaluate(records, enchantment, nil, nil, true)
    return total
end

function Rules.SpellCost(records, spell)
    if not bit32.btest(spell.Flags, 1) then
        return spell.Cost
    end

    local total = Evaluate(records, spell)
    return math.round(total)
end

-- Cast once, when strikes, when used and constant effect, in TES3 record order.
local chargeMultipliers = {
    [0] = 'iMagicItemChargeOnce',
    'iMagicItemChargeStrike',
    'iMagicItemChargeUse',
    'iMagicItemChargeConst',
}

function Rules.MaximumCharge(records, enchantment)
    if not bit32.btest(enchantment.Flags, 1) then
        return enchantment.Charge
    end

    local cost = Rules.EnchantmentCost(records, enchantment)
    return math.round(cost) * Setting(records, chargeMultipliers[enchantment.Type], 1)
end

function Rules.ItemCharge(records, enchantment, charge)
    local maximum = Rules.MaximumCharge(records, enchantment)
    return if charge < 0 then maximum else charge, maximum
end

function Rules.PowerAvailable(used, date)
    return not used or date.DaysPassed * 24 + date.Hour >= used + 24
end

local function BaseChance(stats, school, cost, magicSkill)
    return 2 * (magicSkill or Value(stats.Skills, school)) + Value(stats.Attributes, 'Willpower') / 5
        + Value(stats.Attributes, 'Luck') / 10 - cost
end

function Rules.SpellmakingEffects(records, known)
    local available = {}

    for _, id in known do
        local spell = records.Spells:Get(id)

        if spell and spell.Type == 0 then
            for _, effect in spell.Effects do
                local data = records.MagicEffects:Get(effect.EffectId)

                if data and bit32.btest(data.Flags, 0x200) and bit32.btest(data.Flags, 0x1c0) then
                    available[effect.EffectId] = data
                end
            end
        end
    end

    return available
end

function Rules.CanAddEffect(effects, id, flags)
    if #effects >= 8 then
        return false, 'sNotifyMessage28'
    end

    if not bit32.btest(flags, 3) then
        for _, effect in effects do
            if effect.EffectId == id then
                return false, 'sOnetypeEffectMessage'
            end
        end
    end

    return true
end

function Rules.AllowsRange(flags, range)
    return bit32.btest(flags, bit32.lshift(0x40, range))
end

function Rules.ServicePrice(base, difference)
    return math.max(1, math.floor(math.max(1, base) * (100 - 0.5 * difference) / 100))
end

function Rules.SpellmakingQuote(records, effects, stats, difference)
    if #effects == 0 then
        return 0, 0, 0
    end

    local multiplier = Setting(records, 'fEffectCostMult', 1)
    local total = 0

    -- Custom spells charge for one extra second. Target scales the running total in selection order.
    for _, effect in effects do
        local data = records.MagicEffects:Get(effect.EffectId)
        local units = (effect.Min + effect.Max) * (effect.Duration + 1) + math.max(1, effect.Area)

        total += math.max(1, units * data.BaseCost * multiplier * 0.05)

        if effect.Range == 2 then
            total *= 1.5
        end
    end

    local cost = math.floor(total)
    local base = math.floor(total * Setting(records, 'fSpellMakingValueMult', 1))
    local price = Rules.ServicePrice(base, difference)
    local _, school = Evaluate(records, {Effects = effects}, stats)
    local chance = math.modf(BaseChance(stats, school, cost))

    return cost, math.min(100, chance), price
end

function Rules.Spell(records, spell, stats, sound, starting, magicSkill)
    local total, school = Evaluate(records, spell, stats, magicSkill)
    local cost = if bit32.btest(spell.Flags, 1) then math.round(total) else spell.Cost
    local chance = BaseChance(stats, school, cost, magicSkill) - (sound or 0)

    if not starting then
        local fatigue = stats.Fatigue
        local maximum = fatigue.Maximum or 0
        local ratio = if maximum < 1 then 1 else math.max(0, (fatigue.Current or 0) / maximum)

        chance *= Setting(records, 'fFatigueBase', 1.25) - Setting(records, 'fFatigueMult', 0.5) * (1 - ratio)
    end

    if bit32.btest(spell.Flags, 4) then
        chance = 100
    end

    return cost, math.clamp(chance, 0, 100), school
end

function Rules.CastChance(records, actor, spell)
    local stats = actor.Morrowind.Stats
    local magicSkill = if actor.ClassName == 'Creature' and actor.Record then actor.Record.Magic else nil
    local cost, chance, school = Rules.Spell(records, spell, stats, actor:GetAttribute('Sound'), false, magicSkill)
    local freeCast = actor:GetAttribute('GodMode') == true
    local silenced = (actor:GetAttribute('Silence') or 0) > 0

    if freeCast then
        chance = 100
    elseif silenced or cost > (stats.Magicka.Current or 0) then
        chance = 0
    end

    return cost, chance, school
end

function Rules.Charge(cost, skill)
    return math.max(1, math.floor(cost - cost / 100 * (skill - 10)))
end

function Rules.Inherited(records, actor)
    local character = actor.Morrowind
    local result = {}

    if character then
        local race = character.RaceId and records.Races:Get(character.RaceId)
        local sign = character.BirthSignId and records.BirthSigns:Get(character.BirthSignId)

        for _, source in {race, sign} do
            for _, id in source.Spells do
                result[string.lower(id)] = true
            end
        end
    end

    return result
end

-- Both the HUD and SERVER need the same sources, including duplicate rings.
function Rules.ConstantEffects(records, enum, actor)
    local sources = {}

    for id in Rules.Inherited(records, actor) do
        local spell = records.Spells:Get(id)

        if spell and spell.Type == enum.SpellType.Ability then
            table.insert(sources, {Name = spell.Name, Effects = spell.Effects})
        end
    end

    local equipment = actor.Equipment

    if equipment then
        for _, item in equipment:GetRecords() do
            local enchantment = item.Enchantment

            if enchantment and enchantment.Type == enum.EnchantmentType.ConstantEffect then
                table.insert(sources, {Name = item.Name, Effects = enchantment.Effects})
            end
        end
    end

    return sources
end

function Rules.StartingSpells(records, stats, inherited)
    local limit = Setting(records, 'iAutoPCSpellMax', 10)
    local minimum = Setting(records, 'fAutoPCSpellChance', 30)
    local required = Setting(records, 'iAutoSpellAttSkillMin', 10)
    local mana = Value(stats.Attributes, 'Intelligence') * Setting(records, 'fPCbaseMagickaMult', 1)
    local choices = {}

    for _, spell in records.Spells:GetAll() do
        if spell.Type ~= 0 or not bit32.btest(spell.Flags, 2) or inherited[string.lower(spell.RecordId)] then
            continue
        end

        local cost, chance = Rules.Spell(records, spell, stats, 0, true)
        local eligible = cost <= mana and chance >= minimum

        for _, effect in spell.Effects do
            local skill = effect.SkillId and stats.Skills[effect.SkillId]
            local attribute = effect.AttributeId and stats.Attributes[effect.AttributeId]

            if (skill and skill.Base < required) or (attribute and attribute.Base < required) then
                eligible = false
            end
        end

        if eligible then
            table.insert(choices, {Spell = spell, Cost = cost})
        end
    end

    table.sort(choices, function(a, b)
        return if a.Cost == b.Cost then a.Spell.RecordId < b.Spell.RecordId else a.Cost > b.Cost
    end)

    return choices, math.min(limit, #choices)
end

return table.freeze(Rules)
