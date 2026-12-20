local native, records = ...
local markers = native.ReplicationService:CreateEvent('Numidium.MapMarkers')
local locations

local function NamedExteriors()
    if not locations then
        locations = {}

        for _, cell in records.Cells:GetAll() do
            if not cell.IsInterior and cell.Name ~= '' then
                locations[cell.RecordId] = string.lower(cell.Name)
            end
        end
    end

    return locations
end

local function SendMarkers(player, ids)
    -- Exterior record IDs contain only the grid coordinates and their type.
    -- Keep each event string within the 512 byte limit, including for FillMap.
    local batch = ''

    for id in ids do
        if #batch + #id + 1 > 512 then
            markers:FireClient(player, batch)
            batch = ''
        end

        batch ..= id .. '\n'
    end

    if batch ~= '' then
        markers:FireClient(player, batch)
    end
end

local function Reveal(context, prefix)
    if not context.Player or not context.Actor then
        return
    end

    local known = native.Load(context.Actor, 'MWMapMarkers')
    local added = {}

    for id, name in NamedExteriors() do
        if not known[id] and string.sub(name, 1, #prefix) == prefix then
            known[id] = true
            added[id] = true
        end
    end

    if next(added) then
        native.Save(context.Actor, 'MWMapMarkers', known, true)
        SendMarkers(context.Player, added)
    end
end

return function(service)
    service:RegisterCommand('ShowMap', function(context, name)
        assert(name and name ~= '', 'ShowMap requires a non-empty location name')
        Reveal(context, string.lower(name))
    end)

    service:RegisterCommand('FillMap', function(context)
        Reveal(context, '')
    end)

    -- The first snapshot can precede world UI startup. Replay once the listener is ready.
    local restored = setmetatable({}, {__mode = 'k'})

    markers.OnServerEvent:Connect(function(player)
        if player.Actor and not restored[player] then
            restored[player] = true
            SendMarkers(player, native.Load(player.Actor, 'MWMapMarkers'))
        end
    end)
end
