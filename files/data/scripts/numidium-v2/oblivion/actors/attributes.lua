local Attributes = {}
Attributes.__index = Attributes

function Attributes.new(actor)
    return setmetatable({Actor = actor}, Attributes)
end

function Attributes:InitializePlayer(race, profile)
    local actor = self.Actor.Object
    if race then
        local values = if profile.Sex == 'Female' then race.FemaleAttributes else race.MaleAttributes
        local strength, intelligence, willpower, agility, endurance = values[1], values[2], values[3], values[4], values[6]
        local bonus = if profile.Race == 'High Elf' then 100 elseif profile.Race == 'Breton' then 50 else 0
        local maxima = {
            Health = 2 * endurance,
            Magicka = 2 * intelligence + bonus,
            Fatigue = strength + willpower + agility + endurance,
        }

        for stat, base in maxima do
            local maximum = actor:GetAttribute('Max' .. stat) or base
            actor:SetAttribute('Max' .. stat, maximum, true)
            actor:SetAttribute(stat, actor:GetAttribute(stat) or maximum, true)
        end

        actor:SetAttribute('Speed', actor:GetAttribute('Speed') or values[5], true)
        actor:SetAttribute('Strength', actor:GetAttribute('Strength') or strength, true)
    end
end

function Attributes:Race()
    local actor = self.Actor
    return Appearance.RaceId(actor:Get('Race')) or (actor.Record and actor.Record.RaceId)
end

function Attributes:Sex()
    local actor = self.Actor
    local sex = actor:Get('Sex')
    if sex then
        return if sex == 'Female' then 1 else 0
    end
    if actor.Record then
        return if actor.Record.IsFemale then 1 else 0
    end
end

function Attributes:Level(player)
    local actor = self.Actor
    local level = actor:Get('Level')
    local record = actor.Record
    if not level and record and record.LevelOffset then
        level = math.max(record.MinLevel, record.Level + (player and player:GetAttribute('Level') or 1))
        if record.MaxLevel > 0 then
            level = math.min(level, record.MaxLevel)
        end
    end
    return level or (record and record.Level)
end

function Attributes:Get(name, base)
    local actor = self.Actor
    local object = actor.Object
    if name == 'Health' and not base then
        return actor.Life:Health()
    end
    if name == 'Encumbrance' and object and object.Inventory then
        return if base then object.Inventory.Capacity else object.Inventory.TotalWeight
    end
    return actor:Get(if base then 'Max' .. name else name) or (actor.Record and actor.Record[name])
end

function Attributes:Set(name, value)
    if self.Actor.Object then
        self.Actor.Object:SetAttribute(name, value, true)
        return true
    end
    return false
end

return table.freeze(Attributes)
