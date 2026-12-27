local LevelRules = ...
local Progression = {}
Progression.__index = Progression

function Progression.new(native, settings)
    local self = setmetatable({}, Progression)
    self.Native = native
    self.Settings = settings
    self.SkillIncreased = native.ReplicationService:CreateEvent('Numidium.SkillIncreased')
    self.JailServed = native.ReplicationService:CreateEvent('Numidium.JailServed')

    return self
end

function Progression:ChangeSkill(actor, skill, delta)
    local stats = self.Native.Stats(actor)
    local value = stats[skill] or 0

    if value + delta < 0 or value + delta > 100 then
        return false
    end

    self.Native.Gain(actor, skill, delta)
    return true
end

function Progression:UseFraction(actor, skill, useValue)
    local native = self.Native
    local stats = native.Stats(actor)
    local value = stats[skill]
    local settings = self.Settings

    if not value or value >= 100 then
        return 0
    end

    local major = stats['Major' .. skill]
    local minor = stats['Minor' .. skill]
    local factor = settings.fmiscskillbonus or 1

    if major then
        factor = settings.fmajorskillbonus or 0.75
    elseif minor then
        factor = settings.fminorskillbonus or 1
    end

    local gain, specialization = native.Gain(actor, skill)

    if specialization == stats.Specialization then
        factor *= settings.fspecialskillbonus or 0.8
    end

    local requirement = math.max(0.01, (value + 1) * factor)

    return (useValue or gain) / requirement
end

function Progression:Use(actor, skill, scale, explicit, useValue)
    if (not explicit and actor.ClassName ~= 'Actor') or type(skill) ~= 'string' or not (scale > 0 and scale < math.huge) then
        return false
    end

    -- Ordinary uses grant at most one rank and reset the meter when a rank is earned.
    local fraction = self:UseFraction(actor, skill, useValue)
    return fraction > 0 and self:AddExperience(actor, skill, fraction * scale, true)
end

function Progression:UsesUntilIncrease(actor, skill)
    local fraction = self:UseFraction(actor, skill)

    if fraction <= 0 then
        return math.huge
    end

    local progress = self.Native.Load(actor, 'Progress')
    return math.max(1, math.ceil((1 - (progress[skill] or 0)) / fraction))
end

function Progression:PublishLevel(actor, progress)
    local points = progress.LevelProgress or 0

    actor:SetAttribute('LevelProgress', points, true)
    actor:SetAttribute('CanLevelUp', points >= (self.Settings.ileveluptotal or 10), true)
end

-- Paid lessons commit the rank and gold together. They share the same level
-- and attribute credit as ordinary uses, without resetting partial progress.
function Progression:RecordIncrease(actor, skill, ranks, progress, stats)
    local settings = self.Settings
    local major = stats['Major' .. skill]
    local minor = stats['Minor' .. skill]
    local _, specialization, governing = self.Native.Gain(actor, skill)

    if governing then
        local increases = self.Native.Load(actor, 'SkillIncreases')
        local multiplier = if major then settings.ilevelupmajormultattribute
            elseif minor then settings.ilevelupminormultattribute else settings.ilevelupmiscmultattriubte

        increases[governing] = (increases[governing] or 0) + ranks * (multiplier or 1)
        self.Native.Save(actor, 'SkillIncreases', increases, true)
    end

    if specialization >= 0 then
        local key = 'Specialization' .. specialization

        progress[key] = (progress[key] or 0) + ranks * (settings.ilevelupspecialization or 1)
    end

    if major or minor then
        local points = if major then settings.ilevelupmajormult else settings.ilevelupminormult

        progress.LevelProgress = (progress.LevelProgress or 0) + ranks * (points or 1)
        self:PublishLevel(actor, progress)
    end
end

function Progression:Notify(actor, skill, advanced)
    local player = self.Native.PlayerForActor(actor)

    if player and actor.Morrowind then
        local stats = actor.Morrowind.Stats

        self.SkillIncreased:FireClient(player, skill, stats.Skills[skill].Base, stats.CanLevelUp == true, advanced == true)
    end
end

function Progression:CreditTraining(actor, skill)
    local progress = self.Native.Load(actor, 'Progress')

    self:RecordIncrease(actor, skill, 1, progress, self.Native.Stats(actor))
    self.Native.Save(actor, 'Progress', progress, true)
    self:Notify(actor, skill, self.Native.TimeService:PassTime('Training', 2))
end

-- Experience is measured in fractions of one skill rank. Keep the remainder across increases.
function Progression:AddExperience(actor, skill, amount, fromUse)
    local stats = self.Native.Stats(actor)
    local value = stats[skill]

    if not value or value >= 100 or not (amount > 0 and amount < math.huge) then
        return false
    end

    local progress = self.Native.Load(actor, 'Progress')
    local total = (progress[skill] or 0) + amount
    if fromUse then
        total = math.min(1, total)
    end

    local ranks = math.min(math.floor(total), 100 - value)

    if ranks > 0 then
        if not self:ChangeSkill(actor, skill, ranks) then
            return false
        end

        self:RecordIncrease(actor, skill, ranks, progress, stats)
    end

    progress[skill] = if value + ranks >= 100 then 0 else total - ranks
    self.Native.Save(actor, 'Progress', progress, true)

    if ranks > 0 then
        self:Notify(actor, skill)
    end

    return true
end

function Progression:LevelUp(actor, selected, magic)
    local progress = self.Native.Load(actor, 'Progress')
    local threshold = self.Settings.ileveluptotal or 10
    local stats = actor.Morrowind.Stats
    local choices, count = LevelRules.Choices(actor.Morrowind, function(key)
        return self.Settings[string.lower(key)]
    end)

    if (progress.LevelProgress or 0) < threshold or #selected ~= count then
        return false
    end

    -- Validate the entire allocation before writing any base stat.
    local gains = {}

    for _, id in selected do
        if not choices[id] or gains[id] then
            return false
        end

        gains[id] = choices[id]
    end

    for id, amount in gains do
        stats.Attributes[id].Base += amount
    end

    local healthGain = stats.Attributes.Endurance.Base * (self.Settings.fleveluphealthendmult or 0.1)

    progress.LevelProgress -= threshold
    self.Native.Save(actor, 'SkillIncreases', {}, true)
    self.Native.Save(actor, 'Progress', progress, true)
    self:PublishLevel(actor, progress)
    actor:SetAttribute('Level', stats.Level + 1, true)
    magic:ApplyLevelGains(actor, healthGain, gains)
    return true
end

function Progression:ServeJail(actor, days)
    assert(actor.ClassName == 'Actor' and days >= 1 and days <= 365 and days % 1 == 0)

    local skills = self.Native.Skills

    if #skills == 0 then
        return false
    end

    local before = self.Native.Stats(actor)

    for _ = 1, days do
        local skill = skills[math.random(#skills)]
        self:ChangeSkill(actor, skill, if skill == 'Security' or skill == 'Sneak' then 1 else -1)
    end

    local player = self.Native.PlayerForActor(actor)

    if player then
        -- One private report per sentence, even if several days rolled the same
        -- skill. Send base levels so temporary modifiers and replication timing
        -- cannot change the result displayed by the client.
        local after = self.Native.Stats(actor)
        local changes = {}

        for _, skill in skills do
            if before[skill] ~= after[skill] then
                table.insert(changes, string.format('%s:%d:%d', skill, before[skill], after[skill]))
            end
        end

        self.JailServed:FireClient(player, days, table.concat(changes, ','))
    end

    return true
end

return Progression
