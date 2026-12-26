local Native, Records, State = ...

local Disposition = {}

function Disposition.GetBase(actor, npc)
    local saved = actor.Inventory and actor.Inventory:GetAttribute('Disposition:' .. npc.Id)
    return saved or (npc.Morrowind and npc.Morrowind.BaseDisposition) or 50
end

function Disposition.SetBase(actor, npc, amount)
    actor.Inventory:SetAttribute('Disposition:' .. npc.Id, math.clamp(amount, 0, 100))
end

function Disposition.ApplyPendingChanges(actor, npc)
    if not npc.Record then
        return
    end

    -- A script can change disposition while the NPC is in an unloaded cell.
    local pending = 'Disposition:mod:' .. string.lower(npc.Record.RecordId)
    local change = actor.Inventory:GetAttribute(pending)

    if change then
        local base = Disposition.GetBase(actor, npc)
        actor.Inventory:SetAttribute('Disposition:' .. npc.Id, math.clamp(base + change, 0, 100))
        actor.Inventory:SetAttribute(pending, nil)
    end
end

function Disposition.HasDisease(actor, kind)
    for _, id in Native.Spellbook(actor) do
        local spell = Records.Spells:Get(id)

        if spell and (spell.Type == 2 or spell.Type == 3) and (not kind or spell.Type == kind) then
            return true
        end
    end

    return false
end

local function FactionReaction(actor, factionId)
    local ranks = Native.Load(actor, 'FactionRanks')
    local expelled = Native.Load(actor, 'Expelled')
    local faction = Records.Factions:Get(factionId)
    local changes = Native.Load(Native.Clock, 'FactionReaction/' .. factionId)

    -- A shared faction takes precedence over the NPC's opinion of other memberships.
    if ranks[factionId] then
        if expelled[factionId] then
            return 0, 0
        end

        return State.Reaction(faction, factionId, changes), ranks[factionId]
    end

    local lowest, selected

    for id in ranks do
        if not expelled[id] then
            local reaction = State.Reaction(faction, id, changes)

            -- Match the original ordered faction scan when reactions tie.
            if not lowest or reaction < lowest or (reaction == lowest and id < selected) then
                lowest, selected = reaction, id
            end
        end
    end

    return lowest or 0, if selected then ranks[selected] else 0
end

function Disposition.Unclamped(actor, npc, settings, crimeModifier)
    local value = Disposition.GetBase(actor, npc) + crimeModifier
    local data = npc.Morrowind

    if not data or not npc:IsA('NPC') or actor.ClassName ~= 'Actor' then
        return value
    end

    local player = actor.Morrowind
    local race = actor:GetAttribute('Race') or (player and player.RaceId)

    if race and race ~= '' and string.lower(race) == string.lower(data.RaceId or '') then
        value += settings.fdispracemod or 5
    end

    local personality = player and player.Stats.Attributes.Personality
    local modified = if personality then personality.Modified else actor:GetAttribute('Personality')

    if modified then
        value += (settings.fdisppersonalitymult or 0.5) * (modified - (settings.fdisppersonalitybase or 50))
    end

    if data.FactionId then
        local reaction, rank = FactionReaction(actor, string.lower(data.FactionId))
        local scale = (settings.fdispfactionrankmult or 0.5) * rank + (settings.fdispfactionrankbase or 1)

        value += scale * (settings.fdispfactionmod or 3) * reaction
    end

    value -= (settings.fdispcrimemod or 0) * (actor:GetAttribute('Bounty') or 0)

    if Disposition.HasDisease(actor) then
        value += settings.fdispdiseasemod or -10
    end

    if actor:GetAttribute('Stance') == 'Weapon' then
        value += settings.fdispweapondrawn or -5
    end

    return value
end

function Disposition.GetDerived(actor, npc, settings, modifier)
    local value = Disposition.Unclamped(actor, npc, settings, modifier)
    local charm = npc:GetAttribute('Charm') or 0

    return math.clamp(math.floor(value + charm), 0, 100)
end

return table.freeze(Disposition)
