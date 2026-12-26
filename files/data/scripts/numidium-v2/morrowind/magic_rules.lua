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

function Rules.SpellmakingEffects(records, known, enchanting)
    local available = {}

    for _, id in known do
        local spell = records.Spells:Get(id)

        if spell and spell.Type == 0 then
            for _, effect in spell.Effects do
                local data = records.MagicEffects:Get(effect.EffectId)

                if data and bit32.btest(data.Flags, if enchanting then 0x400 else 0x200) and bit32.btest(data.Flags, 0x1c0) then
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

function Rules.CastChance(records, actor, spell, costPaid)
    local stats = actor.Morrowind.Stats
    local magicSkill = if actor.ClassName == 'Creature' and actor.Record then actor.Record.Magic else nil
    local cost, chance, school = Rules.Spell(records, spell, stats, actor:GetAttribute('Sound'), false, magicSkill)
    local freeCast = actor:GetAttribute('GodMode') == true
    local silenced = (actor:GetAttribute('Silence') or 0) > 0

    if freeCast then
        chance = 100
    elseif silenced or (not costPaid and cost > (stats.Magicka.Current or 0)) then
        chance = 0
    end

    return cost, chance, school
end

function Rules.Charge(cost, skill)
    return math.max(1, math.floor(cost - cost / 100 * (skill - 10)))
end

local function Integer(value, minimum, maximum)
    local number = tonumber(value)

    if number and number % 1 == 0 and number >= minimum and number <= maximum then
        return number
    end
end

function Rules.ReadEffects(records, stats, known, fields, first, enchanting, constant)
    local effects = {}
    local available = Rules.SpellmakingEffects(records, known, enchanting)

    for index = first, #fields do
        local parts = string.split(fields[index], '|')
        local id = parts[1]
        local data = available[id]

        if #parts ~= 8 or not data or not Rules.CanAddEffect(effects, id, data.Flags) then
            return
        end

        local range = Integer(parts[2], 0, 2)
        local limit = if bit32.btest(data.Flags, 8) then 1 else 100
        local minimum = Integer(parts[3], 1, limit)
        local maximum = Integer(parts[4], minimum or 1, limit)
        local duration = Integer(parts[5], 1, if bit32.btest(data.Flags, 4) then 1 else 1440)
        local area = Integer(parts[6], 0, if range == 0 then 0 else 50)
        local skill, attribute = parts[7], parts[8]

        if not range or (constant and (range ~= 0 or duration ~= 1))
            or (not constant and not Rules.AllowsRange(data.Flags, range)) or not minimum or not maximum or not duration or not area
            or bit32.btest(data.Flags, 1) ~= (skill ~= '') or bit32.btest(data.Flags, 2) ~= (attribute ~= '')
            or (skill ~= '' and not records.Skills:Get(skill)) or (attribute ~= '' and not stats.Attributes[attribute]) then
            return
        end

        table.insert(effects, {
            EffectId = id, Range = range, Min = minimum, Max = maximum, Duration = duration,
            Area = area, SkillId = skill, AttributeId = attribute,
        })
    end

    return effects
end

function Rules.CanEnchant(item)
    local record = item and item.Record

    return record and not record.Enchantment and not item:GetAttribute('Bound')
        and (item:IsA('Armor') or item:IsA('Clothing') or item:IsA('Weapon')
            or (item:IsA('Book') and record.IsScroll))
end

function Rules.RechargeMaximum(records, item)
    local enchantment = item.Record and item.Record.Enchantment

    if enchantment and (enchantment.Type == 1 or enchantment.Type == 2) and item.Charge >= 0 then
        local maximum = Rules.MaximumCharge(records, enchantment)
        return if item.Charge < maximum then maximum else nil
    end
end

function Rules.SoulCharge(records, item)
    local creature = item and item.Soul ~= '' and records.Creatures:Get(item.Soul)
    return if creature then creature.Soul else 0
end

function Rules.EnchantStyles(records, enum, item, charge)
    local style = enum.EnchantmentType

    if not item or item:IsA('Book') then
        return {style.CastOnce}
    end

    local styles = {}

    if item:IsA('Weapon') then
        local kind = item.Record.Type

        if kind >= enum.WeaponType.MarksmanThrown then
            return {style.WhenStrikes}
        elseif kind < enum.WeaponType.MarksmanBow then
            table.insert(styles, style.WhenStrikes)
        end
    end

    table.insert(styles, style.WhenUsed)

    if charge >= Setting(records, 'iSoulAmountForConstantEffect', 400) then
        table.insert(styles, style.ConstantEffect)
    end

    return styles
end

function Rules.EnchantQuote(records, enum, effects, item, style, charge, stats, terms)
    local constant = style == enum.EnchantmentType.ConstantEffect
    local duration = Setting(records, 'fEnchantmentConstantDurationMult', 100)
    local multiplier = Setting(records, 'fEffectCostMult', 1)
    local cost, points, precise = 0, 0, 0

    -- Capacity sums the rounded running costs. Chance uses their full precision,
    -- while the enchanter charges only for the final running cost.
    for _, effect in effects do
        local data = records.MagicEffects:Get(effect.EffectId)
        local magnitude = math.max(1, effect.Min) + math.max(1, effect.Max)
        local units = magnitude * (if constant then duration else effect.Duration) + math.max(1, effect.Area)

        cost = math.max(1, cost + units * data.BaseCost * multiplier * 0.05)

        if effect.Range == 2 then
            cost *= 1.5
        end

        precise += cost
        points += math.floor(cost)
    end

    local count, factor = 1, 1

    if item and item:IsA('Weapon') and item.Record.Type >= enum.WeaponType.MarksmanThrown
        and terms.Projectiles > 0 and precise > 0 then
        count = math.clamp(math.floor(charge * terms.Projectiles / precise), 1, item.Count)
        factor = 0.125
    end

    local capacity = if item then item.Record.EnchantCapacity * 10 else 0
    local skill = Value(stats.Skills, 'Enchant')
    local rating = skill + 0.2 * Value(stats.Attributes, 'Intelligence') + 0.1 * Value(stats.Attributes, 'Luck')
    local penalty = precise * Setting(records, 'fEnchantmentChanceMult', 1) * factor * count
    local chance = (rating - penalty) * terms.Fatigue
    local base = math.floor(cost * Setting(records, 'fEnchantmentValueMult', 1))
    local price = Rules.ServicePrice(base, terms.Difference) * math.floor(count * factor)

    if constant then
        chance *= Setting(records, 'fEnchantmentConstantChanceMult', 1)
    end

    return {
        Capacity = math.floor(capacity * Setting(records, 'fEnchantmentMult', 0.1)),
        Points = points,
        Cost = if constant then 0 else points,
        CastCost = Rules.Charge(if constant then 0 else points, skill),
        Charge = if constant then 0 else math.floor(charge / count),
        Count = count,
        Chance = math.clamp(math.floor(chance), 0, 100),
        Price = if terms.SelfEnchant then 0 else math.max(1, price),
    }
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
