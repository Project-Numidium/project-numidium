local Native, Records = ...
local State = {}
State.Load = Native.Load

local function Key(value)
    return string.lower(value or '')
end

local function SaveValue(object, group, key, value)
    local data = Native.Load(object, group)
    data[key] = value

    Native.Save(object, group, data, true)
end

State.SetValue = SaveValue

function State.Forget(actor, group, key)
    SaveValue(actor, group, key, nil)
end

function State.Remember(actor, group, key)
    SaveValue(actor, group, key, true)
end

function State.Reputation(actor)
    local saved = Native.Load(actor, 'Reputation').Value

    if saved then
        return saved
    end

    return if actor:IsA('NPC') and actor.Record then actor.Record.Reputation or 0 else 0
end

local function FactionId(context, id)
    return Key(id or (context.Target and context.Target.Morrowind.FactionId))
end

function State.FactionNames(actor, speaker)
    local data = speaker.Morrowind
    local id = Key(data.FactionId)
    local faction = if id ~= '' then Records.Factions:Get(id) else nil

    if not faction then
        return {Faction = data.FactionId}
    end

    local ranks = faction.Ranks
    local playerRank = if actor then Native.Load(actor, 'FactionRanks')[id] or -1 else -1

    -- ESM ranks start at zero. Joining dialogue uses the first title even for non-members.
    return {
        Faction = faction.Name,
        Rank = ranks[(data.FactionRank or -1) + 1],
        PlayerRank = ranks[math.max(0, playerRank) + 1],
        NextRank = ranks[math.min(#ranks, playerRank + 2)],
    }
end

function State.Reaction(faction, id, changes)
    if changes[id] then
        return changes[id]
    end

    if faction then
        for _, reaction in faction.Reactions do
            if Key(reaction.FactionId) == id then
                return reaction.Reaction
            end
        end
    end

    return 0
end

local function DeadCount(id)
    return Native.Load(Native.Clock, 'Deaths')[Key(id)] or 0
end

function State.RegisterCommands(service, bridge)
    State.ScriptService = service
    State.Bridge = bridge

    service:RegisterCommand('ForceGreeting', function(context)
        local actor = context.Actor
        local speaker = context.Target

        if not speaker or not speaker:IsA('Actor') or speaker:GetAttribute('Disabled') then
            return
        end

        if actor:GetAttribute('Werewolf')
            and service:GetObjectLocal(actor, speaker, 'allowwerewolfforcegreeting') == nil then
            return
        end

        Native.RequestConversation(actor, speaker)
    end)

    service:RegisterFunction('GetDeadCount', function(_, id)
        return DeadCount(id)
    end)

    service:RegisterFunction('GetReputation', function(context)
        return State.Reputation(context.Target)
    end)

    service:RegisterFunction('GetPCFacRep', function(context, id)
        return Native.Load(context.Actor, 'FactionReputation')[FactionId(context, id)] or 0
    end)

    service:RegisterFunction('GetFactionReaction', function(_, first, second)
        local changes = Native.Load(Native.Clock, 'FactionReaction/' .. Key(first))
        return State.Reaction(Records.Factions:Get(first), Key(second), changes)
    end)

    for _, prefix in {'Set', 'Mod'} do
        service:RegisterCommand(prefix .. 'Reputation', function(context, value)
            local base = if prefix == 'Mod' then State.Reputation(context.Target) else 0
            SaveValue(context.Target, 'Reputation', 'Value', base + value)
        end)

        service:RegisterCommand(prefix .. 'PCFacRep', function(context, value, id)
            local faction = FactionId(context, id)
            local base = if prefix == 'Mod' then Native.Load(context.Actor, 'FactionReputation')[faction] or 0 else 0

            if faction ~= '' then
                SaveValue(context.Actor, 'FactionReputation', faction, base + value)
            end
        end)

        service:RegisterCommand(prefix .. 'FactionReaction', function(_, first, second, value)
            local group = 'FactionReaction/' .. Key(first)
            local changes = Native.Load(Native.Clock, group)
            local base = if prefix == 'Mod' then State.Reaction(Records.Factions:Get(first), Key(second), changes) else 0

            SaveValue(Native.Clock, group, Key(second), base + value)
        end)
    end
end

return State
