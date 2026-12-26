-- Only install the request endpoint in a private world. Never accept a sender,
-- permission, object ID or executable code supplied by the command line.
local CommandService, replication, private = ...
local commands = {}
local names = {}

function CommandService:RegisterCommand(spec)
    assert(type(spec.Name) == 'string' and spec.Name:match('^[%a_][%w_]*$'), 'Invalid command name')
    assert(type(spec.Execute) == 'function' and type(spec.Description) == 'string', 'Invalid command handler')
    local key = string.lower(spec.Name)

    assert(not commands[key], 'Command already registered: ' .. spec.Name)
    local definition = table.clone(spec)
    definition.Arguments = {}

    for _, arg in spec.Arguments or {} do
        assert(type(arg.Name) == 'string' and (not arg.Type or arg.Type == 'Number'
            or arg.Type == 'Integer' or arg.Type == 'String'), 'Invalid command argument')
        table.insert(definition.Arguments, table.clone(arg))
    end

    commands[key] = definition
    table.insert(names, spec.Name)
end

if not private then
    return
end

local endpoint = replication:CreateEvent('Numidium.Command')
local registry = {Selection = replication:CreateEvent('Numidium.Command.Select')}

local function Usage(spec)
    local usage = spec.Name

    for _, arg in spec.Arguments or {} do
        usage ..= if arg.Optional then ' [' .. arg.Name .. ']' else ' <' .. arg.Name .. '>'
    end

    return usage .. '  ' .. spec.Description
end

local function Matches(values, prefix)
    local matches = {}
    prefix = string.lower(prefix)

    for _, value in values do
        if string.lower(value):sub(1, #prefix) == prefix then
            table.insert(matches, value)
        end
    end

    table.sort(matches)
    return matches
end

CommandService:RegisterCommand({
    Name = 'help',
    Description = 'List commands by prefix or show usage',
    Arguments = {{Name = 'command', Optional = true}},
    Execute = function(_, name)
        local spec = name and commands[string.lower(name)]

        if spec then
            return Usage(spec)
        end

        local matches = Matches(names, name or '')

        if not name then
            local general = {}

            for _, command in matches do
                if not command:match('^Get') and not command:match('^Mod') and not command:match('^Set') then
                    table.insert(general, command)
                end
            end

            return table.concat(general, '  ') .. '\nUse help Get, help Set or help Mod to list stat commands.'
                .. '\nExamples: player->SetStrength 100, player->AddItem "gold_001" 100, GetDisposition'
        end

        return if #matches > 0 then table.concat(matches, '  ') else 'No matching commands'
    end,
})

local function Tokens(line, completing)
    local tokens = {}
    local pos = 1
    local start

    while true do
        start = line:find('[^%s,]', pos)

        if not start then
            if completing then
                table.insert(tokens, '')
            end

            return tokens, #line + 1
        end

        local quoted = line:sub(start, start) == '"'
        local first = if quoted then start + 1 else start
        local last = if quoted then line:find('"', first, true) else line:find('[%s,]', first)
        assert(last or not quoted or completing, 'Missing closing quote')
        table.insert(tokens, line:sub(first, if last then last - 1 else -1))

        if not last or (quoted and last == #line) then
            return tokens, start
        end

        pos = last + 1
    end
end

local function Complete(tokens, prefix, spec)
    local values = names
    local arg = spec and spec.Arguments and spec.Arguments[#tokens - 1]

    if #tokens > 1 and string.lower(tokens[1]) ~= 'help' then
        if not arg or not registry.Complete then
            return '', 'No completion available'
        end

        values = registry.Complete(arg, tokens) or {}
    end

    local matches = Matches(values, tokens[#tokens])

    if #matches == 0 then
        return '', 'No matches'
    elseif #matches == 1 then
        local value = matches[1]
        return prefix .. (if value:find('[%s,]') then '"' .. value .. '"' else value) .. ' ', ''
    end

    local common = matches[1]

    for _, name in matches do
        while #common > 0 and string.lower(name:sub(1, #common)) ~= string.lower(common) do
            common = common:sub(1, -2)
        end
    end

    while not utf8.len(common) do
        common = common:sub(1, -2)
    end

    local more = if #matches > 20 then '  (+' .. (#matches - 20) .. ')' else ''
    return prefix .. (if common:find('[%s,]') then '"' else '') .. common,
        table.concat(matches, '  ', 1, math.min(20, #matches)) .. more
end

local function Dispatch(player, line, selected, completing)
    assert(not selected or (type(selected) == 'userdata' and selected:IsA('WorldObject')), 'Invalid target')
    local actor = player.Actor
    assert(actor and actor.IsValid, 'Player is unavailable')
    local target = selected or actor
    local qualifier, start = line:match('^%s*([%w_]+)%s*%-%>%s*()')

    if qualifier then
        qualifier = string.lower(qualifier)
        assert(qualifier == 'player' or qualifier == 'selected', 'Use player-> or selected->')
        target = if qualifier == 'player' then actor else selected
    end

    start = start or 1
    local tokens, offset = Tokens(line:sub(start), completing)
    local key = string.lower(tokens[1] or '')

    if key == 'set' and #tokens == 4 and string.lower(tokens[3]) == 'to' then
        key = 'set' .. string.lower(tokens[2])
        tokens = {key, tokens[4]}
    end

    local spec = commands[key]

    if completing then
        return Complete(tokens, line:sub(1, start + offset - 2), spec)
    end

    assert(spec, 'Unknown command. Type help for a list.')
    assert(target and target.IsValid, 'Select a world object first')
    assert(not spec.Target or target:IsA(spec.Target), 'Expected target type ' .. (spec.Target or 'Object'))
    local args = {}
    local schema = spec.Arguments or {}

    assert(#tokens <= #schema + 1, Usage(spec))

    for index, arg in schema do
        local value = tokens[index + 1]

        if value == nil then
            assert(arg.Optional, Usage(spec))
        elseif arg.Type == 'Number' or arg.Type == 'Integer' then
            local n = tonumber(value)
            assert(n and math.abs(n) <= 10000000 and (arg.Type ~= 'Integer' or n % 1 == 0), 'Invalid ' .. arg.Name)
            args[index] = n
        else
            assert(value ~= '', 'Missing ' .. arg.Name)
            args[index] = value
        end
    end

    local result = spec.Execute({Player = player, Actor = actor, Target = target}, table.unpack(args, 1, #schema))
    -- For execution the reply can identify an object to inspect on the rendering client.
    -- Completion instead returns replacement text in the same slot.
    return if spec.InspectTarget then target else '', if result == nil then 'OK' else tostring(result)
end

endpoint.OnServerEvent:Connect(function(player, sequence, line, completing, selected)
    if type(sequence) ~= 'number' or type(line) ~= 'string' or #line > 512
        or line:find('%c') or not utf8.len(line) or type(completing) ~= 'boolean' then
        return
    end

    local ok, replacement, output = pcall(Dispatch, player, line, selected, completing)

    if not ok then
        output = tostring(replacement):gsub('^.-:%d+: ', '')
        replacement = ''
    end

    if not utf8.len(output) then
        output = 'Invalid command output'
        ok = false
    end

    -- Six strings fit alongside the request sequence and status flag.
    local parts = {}

    for index = 1, 5 do
        if #output <= 512 then
            table.insert(parts, output)
            break
        end

        local cut = utf8.offset(output, 0, 509)
        table.insert(parts, output:sub(1, cut - 1) .. (if index == 5 then '...' else ''))
        output = output:sub(cut)
    end

    if type(replacement) == 'string' and #replacement > 512 then
        replacement = ''
    end

    endpoint:FireClient(player, sequence, ok, replacement, table.unpack(parts))
end)

registry.Register = function(spec)
    CommandService:RegisterCommand(spec)
end

return registry
