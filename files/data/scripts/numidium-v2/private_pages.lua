-- Owner-private, append-only streams. Offsets are revisions, never object IDs.
-- Keep one immutable encoded page per reader until its last fragment is sent.
local PrivatePages = {}
-- Four 512-byte arguments fit one remote event. Bound each response to four events
-- so ordinary pages arrive in one round trip without queuing an entire journal.
local fragmentSize = 2048
local batchSize = fragmentSize * 4

function PrivatePages.Serve(channel, codec, countRows, readRows)
    local readers = setmetatable({}, {__mode = 'k'})
    local owners = setmetatable({}, {__mode = 'kv'})

    channel.OnServerEvent:Connect(function(player, offset, position)
        local actor = player.Actor
        if not actor or type(offset) ~= 'number' or offset < -1 or offset % 1 ~= 0
            or type(position) ~= 'number' or position < 1 or position % 1 ~= 0 then
            return
        end

        local count = countRows(actor)
        owners[actor] = player
        if offset == -1 or offset >= count then
            channel:FireClient(player, count)
            return
        end

        local page = readers[player]
        if position == 1 then
            page = {Offset = offset, Data = codec:Encode(readRows(actor, offset))}
            readers[player] = page
        elseif not page or page.Offset ~= offset or page.Next ~= position then
            return
        end

        local size = #page.Data
        for first = position, math.min(size, position + batchSize - 1), fragmentSize do
            local parts = {}
            for i = first, math.min(size, first + fragmentSize - 1), 512 do
                table.insert(parts, string.sub(page.Data, i, i + 511))
            end
            channel:FireClient(player, count, offset, first, size, table.unpack(parts))
        end
        page.Next = position + batchSize
        if page.Next > size then
            readers[player] = nil
        end
    end)

    return function(actor, count)
        local owner = owners[actor]
        if owner and owner.IsValid then
            pcall(channel.FireClient, channel, owner, count)
        end
    end
end

function PrivatePages.Subscribe(channel, codec, append, complete)
    local revision, latest = 0, 0
    local fragments, position = {}, 1
    local pending, opened = false, false

    local function Request()
        if not pending then
            pending = true
            channel:FireServer(revision, position)
        end
    end

    channel.OnClientEvent:Connect(function(count, offset, first, size, ...)
        latest = math.max(latest, count)

        if offset then
            if revision ~= offset or position ~= first then
                return
            end
            local part = table.concat({...})
            table.insert(fragments, part)
            position += #part

            if position <= size and (position - 1) % batchSize ~= 0 then
                return
            end

            pending = false
            if position > size then
                local rows = codec:Decode(table.concat(fragments))
                table.clear(fragments)
                position = 1
                for _, row in rows do
                    append(row)
                    revision += 1
                end
            end
        elseif count == revision then
            pending = false
        end

        if not opened then
            return
        elseif revision < latest then
            Request()
        elseif offset then
            complete(revision)
        end
    end)

    -- Subscribe with a revision probe so a concurrent append cannot race the first read.
    channel:FireServer(-1, 1)
    return function()
        opened = true
        if revision < latest then
            Request()
        else
            -- Recheck on open in case the initial probe preceded actor assignment.
            channel:FireServer(-1, 1)
        end
    end
end

return table.freeze(PrivatePages)
