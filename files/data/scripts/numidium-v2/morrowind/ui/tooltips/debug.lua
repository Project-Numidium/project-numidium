local records = Numidium.Morrowind.Records
local Debug = {}

local function AddField(description, name, value)
    if value and value ~= '' then
        description:Line(name .. ': ' .. tostring(value))
    end
end

local function AddFaction(description, id, rank)
    if not id or id == '' then
        return
    end

    local faction = records.Factions:Get(id)
    AddField(description, 'Owner Faction', if faction and faction.Name ~= '' then faction.Name else id)

    if rank and rank >= 0 then
        local name = faction and faction.Ranks[rank + 1]
        AddField(description, 'Rank', if name and name ~= '' then name else rank)
    end
end

function Debug.Append(description, target)
    local record = target.Record
    local reference = if target:IsA('Actor') then nil else target.Morrowind

    AddField(description, 'ID', record and record.RecordId)
    AddField(description, 'Script', (record and record.ScriptId) or target.Script)
    AddField(description, 'Owner', target.Owner)
    AddFaction(description, target.Faction, reference and reference.OwnerRank)

    if not reference then
        return
    end

    for key, count in reference.StolenFrom do
        local owner = string.gsub(key, '^%w+:', '')
        description:Line(string.format('Stolen %d from %s', count, owner))
    end

    AddField(description, 'Global', reference.OwnerGlobal)
end

return table.freeze(Debug)
