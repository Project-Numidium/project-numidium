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
            local maximum = actor.Life['Max' .. stat] or base
            ObjectFields.Write(actor, ObjectFields.Life['Max' .. stat], maximum)
            ObjectFields.Write(actor, ObjectFields.Life[stat], actor.Life[stat] or maximum)
        end

        ObjectFields.Write(actor, ObjectFields.Attributes.Speed, actor.Attributes.Speed or values[5])
        ObjectFields.Write(actor, ObjectFields.Attributes.Strength, actor.Attributes.Strength or strength)
    end
end

function Attributes:Race()
    local actor = self.Actor
    return Appearance.RaceId(actor.Object and actor.Object.Attributes.Race) or (actor.Record and actor.Record.RaceId)
end

function Attributes:Sex()
    local actor = self.Actor
    local sex = actor.Object and actor.Object.Attributes.Sex
    if sex then
        return if sex == 'Female' then 1 else 0
    end
    if actor.Record then
        return if actor.Record.IsFemale then 1 else 0
    end
end

function Attributes:Level(player)
    local actor = self.Actor
    local level = actor.Object and actor.Object.Attributes.Level
    local record = actor.Record
    if not level and record and record.LevelOffset then
        level = math.max(record.MinLevel, record.Level + (player and player.Attributes.Level or 1))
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
        ObjectFields.Write(self.Actor.Object, ObjectFields.Attributes[name] or ObjectFields.Life[name], value)
        return true
    end
    return false
end

return table.freeze(Attributes)
