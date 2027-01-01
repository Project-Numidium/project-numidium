local Factions = {}
Factions.__index = Factions

function Factions.new(actor)
    return setmetatable({Actor = actor}, Factions)
end

function Factions:GetRank(id)
    local actor = self.Actor
    if actor.Object then
        return actor.Object.Factions:GetRank(id)
    end
    for _, membership in (actor.Record and actor.Record.Factions or {}) do
        if membership.Id == id then
            return membership.Rank
        end
    end
    return -1
end

function Factions:SharesWith(other)
    for _, membership in self.Actor.Record.Factions or {} do
        if self:GetRank(membership.Id) >= 0 and other.Factions:GetRank(membership.Id) >= 0 then
            return true
        end
    end
    return false
end

local function DispositionKey(world, owner, target)
    if target.Form == 0x14 then
        return 'CharacterWorld', world.Bridge:Listener(), owner.Id
    end
    return 'World', nil, owner.Id .. '/' .. target.Id
end

function Factions.ModifyDisposition(world, owner, target, delta)
    local scope, player, key = DispositionKey(world, owner, target)
    if scope == 'CharacterWorld' and not player then
        return false
    end
    local pages = world.Services.PersistenceService
    local value = pages:Get(scope, player, 'OBDisposition', key) or 0
    pages:Set(scope, player, 'OBDisposition', key, value + delta)
    return true
end

function Factions:GetDisposition(target)
    local actor = self.Actor
    local scope, player, key = DispositionKey(actor.World, actor, target)
    local modifier = actor:Get('Disposition:' .. target.Id) or 0
    if player or scope == 'World' then
        local pages = actor.World.Services.PersistenceService
        modifier += pages:Get(scope, player, 'OBDisposition', key) or 0
    end
    return math.clamp((actor.Object and actor.Object.Factions.Disposition or 50) + modifier, 0, 100)
end

function Factions.SetReaction(world, faction, other, value)
    world.Services.PersistenceService:Set('World', nil, 'OBReaction', faction .. '/' .. other, value)
end

function Factions:IsHostileTo(target)
    local actor = self.Actor
    local pages = actor.World.Services.PersistenceService
    for _, faction in actor.Record.Factions or {} do
        for _, other in target.Record.Factions or {} do
            local key = faction.Id .. '/' .. other.Id
            local reaction = pages:Get('World', nil, 'OBReaction', key)
            if reaction and reaction + 100 <= (actor.Object.Attributes.Aggression or 0) then
                return true
            end
        end
    end
    return false
end

return table.freeze(Factions)
