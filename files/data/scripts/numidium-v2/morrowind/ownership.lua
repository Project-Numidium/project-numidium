-- SERVER receives the authoritative state reader. CLIENT sees only its own projected facts.
local Ownership = {}
Ownership.__index = Ownership

function Ownership.new(native)
    return setmetatable({Native = native}, Ownership)
end

function Ownership:GetFactionRank(actor, faction)
    local key = string.lower(faction)
    local data = actor.Morrowind
    local ranks = if self.Native then self.Native.Load(actor, 'FactionRanks') else data and data.FactionRanks

    if ranks and ranks[key] ~= nil then
        return ranks[key]
    end

    if data and string.lower(data.FactionId or '') == key then
        return data.FactionRank
    end

    return nil
end

function Ownership:IsExpelled(actor, faction)
    local data = actor.Morrowind
    local expelled = if self.Native then self.Native.Load(actor, 'Expelled') else data and data.Expelled

    return expelled ~= nil and expelled[string.lower(faction)] == true
end

-- An acquisition may already have cleared the stack or merged it with another one.
-- Use the transaction's original reference fields in that case.
function Ownership:GetOwner(actor, item, source, event)
    if source and source:IsA('Actor') then
        return nil
    end

    local target = source or item
    local original = if source then nil else event
    local fields = original or target
    local reference = original or target.Morrowind or {}

    if target:IsA('Container') and target.Record and string.lower(target.Record.RecordId) == 'stolen_goods' then
        return 'Owner:stolen_goods'
    end

    local global = reference.OwnerGlobal

    if global and global ~= '' then
        local value = if self.Native then self.Native.Global(actor, global) else reference.OwnerGlobalValue

        if value and value ~= 0 then
            return nil
        end
    end

    local owner = string.lower(fields.Owner or '')
    local faction = string.lower(fields.Faction or '')

    if owner ~= '' and owner ~= 'player' then
        return 'Owner:' .. owner
    end

    if faction ~= '' then
        local rank = self:GetFactionRank(actor, faction)

        if not rank or rank < (reference.OwnerRank or 0) or self:IsExpelled(actor, faction) then
            return 'Faction:' .. faction
        end
    end

    return nil
end

function Ownership:IsOwned(item)
    return (item.Owner or '') ~= '' or (item.Faction or '') ~= ''
end

function Ownership:WouldSteal(actor, item, source)
    return self:GetOwner(actor, item, source) ~= nil
end

function Ownership:CanUse(actor, target, source)
    if not actor or actor == target then
        return true
    end

    if target:IsA('Door') and not target.Locked and not target.Trapped then
        return true
    end

    if target:IsA('NPC') then
        if target:GetAttribute('Dead') or target:GetAttribute('CombatTarget') then
            return true
        end

        return not actor:GetAttribute('Sneaking') and not target:GetAttribute('KnockedDown')
    end

    if target:IsA('Activator') then
        local scriptId = target.Record and target.Record.ScriptId or ''

        if string.sub(string.lower(scriptId), 1, 3) ~= 'bed' then
            return true
        end
    end

    return not self:WouldSteal(actor, target, source)
end

return table.freeze(Ownership)
