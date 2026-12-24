-- Merge equivalent wares for display and pricing without losing their individual sources.
local Stock = {}

local currency = {gold_001 = true, gold_005 = true, gold_010 = true, gold_025 = true, gold_100 = true}

function Stock.IsGold(item)
    return currency[string.lower(item.Record.RecordId)] == true
end

local function StackKey(item)
    if item.Script ~= '' then
        return item.Id
    end

    return table.concat({item.Record.RecordId, item.Condition, item.Charge, item.Soul}, '\0')
end

function Stock.Group(items)
    local groups = {}

    for _, item in items do
        local key = StackKey(item)
        local group = groups[key]

        if not group then
            group = {Items = {}, Count = 0, First = item}
            groups[key] = group
        end

        table.insert(group.Items, item)
        group.Count += item.Count

        if item.Id < group.First.Id then
            group.First = item
        end
    end

    return groups
end

return table.freeze(Stock)
