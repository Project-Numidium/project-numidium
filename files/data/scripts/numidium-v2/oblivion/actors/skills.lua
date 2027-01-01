-- Use the same skill and mastery rules as movement prediction.
local ActorSkills = {}
ActorSkills.__index = ActorSkills

function ActorSkills.new(actor)
    return setmetatable({Actor = actor}, ActorSkills)
end

function ActorSkills:GetLevel(name)
    return Skills.GetLevel(self.Actor.Object or self.Actor, name)
end

function ActorSkills:GetBaseLevel(name)
    return Skills.GetBaseLevel(self.Actor.Object or self.Actor, name)
end

function ActorSkills:GetRank(name)
    return Skills.GetRank(self.Actor.Object or self.Actor, name)
end

function ActorSkills:Initialize(race)
    Skills.InitializePlayer(self.Actor.Object, race)
end

return table.freeze(ActorSkills)
