-- Console policy and Morrowind command vocabulary. Only registered in a private session.
local Registry, Combat, Crime, Records, Vector3, Dialogue = ...
local native = Combat.Native
local inventory = native.Inventory
local simulation = Combat.Simulation
local time = native.TimeService

Registry.Selection.OnServerEvent:Connect(function(player, id)
    if type(id) ~= 'string' or #id > 10 or not id:match('^%d+$') then
        return
    end

    local target = simulation:ResolvePlacement(id)
    if not target then
        Registry.Selection:FireClient(player, id)
    end
end)

local function Register(name, description, target, args, execute)
    Registry.Register({Name = name, Description = description, Target = target, Arguments = args, Execute = execute})
end

Register('FillJournal', 'Add all journal entries and topic responses over subsequent simulation ticks', nil, {}, function(c)
    return Dialogue.Journal.Fill(c.Actor)
end)

local function Arg(name, kind, optional)
    return {Name = name, Type = kind, Optional = optional, Completion = if not kind then name else nil}
end

local function Record(group, id)
    local record = Records[group]:Get(id)
    assert(record, 'Unknown ' .. group .. ' record: ' .. id)
    return record
end

local itemGroups = {
    'Weapons', 'Armor', 'Clothing', 'Potions', 'Books', 'Ingredients', 'Lights',
    'Miscellaneous', 'Apparatus', 'RepairTools', 'Probes', 'Lockpicks',
}
local spawnGroups = {'NPCs', 'Creatures', 'Containers'}
local groups = table.clone(itemGroups)

for _, group in spawnGroups do
    table.insert(groups, group)
end

for _, group in {'Spells', 'Cells', 'Factions', 'Enchantments', 'MagicEffects', 'Classes', 'Races', 'BirthSigns',
    'Statics', 'Activators', 'Doors'} do
    table.insert(groups, group)
end

local function Groups(kind)
    if kind == 'item' then
        return itemGroups
    elseif kind == 'spawn' then
        return spawnGroups
    end

    for _, group in groups do
        local key = string.lower(group)
        if key == kind or key == kind .. 's' then
            return {group}
        end
    end

    error('Use one of: item, ' .. table.concat(groups, ', '))
end

local function Find(kind, query, complete)
    local found = {}
    local seen = {}
    query = string.lower(query or '')

    for _, group in Groups(string.lower(kind)) do
        for _, record in Records[group]:GetAll() do
            local id = record.RecordId
            local name = record.Name

            if complete then
                local value = if group == 'Cells' and name ~= '' then name else id

                if not seen[value] and string.lower(value):sub(1, #query) == query then
                    seen[value] = true
                    table.insert(found, value)
                end
            elseif string.find(string.lower(id), query, 1, true) or string.find(string.lower(name), query, 1, true) then
                table.insert(found, if name == '' or name == id then id else id .. '  ' .. name)

                if #found == 40 then
                    table.insert(found, 'Limit reached. Narrow your search.')
                    return found
                end
            end
        end
    end

    return found
end

function Registry.Complete(arg, tokens)
    if arg.Name == 'category' then
        return groups
    elseif arg.Name == 'skill' then
        return native.Skills
    elseif arg.Completion then
        return Find(arg.Completion, tokens[#tokens], true)
    end
end

Register('Search', 'Search record IDs and names', nil, {Arg('category'), Arg('text', 'String', true)}, function(_, kind, query)
    local found = Find(kind, query)
    return if #found > 0 then table.concat(found, '\n') else 'No matching records'
end)

local function Inspect(object)
    local record = object.Record
    return string.format('%s  %s  %s  [%s]', object.ClassName, object.Name, if record then record.RecordId else '', object.Id)
end

local function ObjectInfo(context)
    local target = context.Target
    local position = target.Position
    local angles = target.Rotation:ToEulerAngles() * (180 / math.pi)

    return table.concat({
        Inspect(target),
        if target:GetAttribute('Disabled') then 'Disabled' else 'Enabled',
        string.format('Position: %.2f  %.2f  %.2f', position.X, position.Y, position.Z),
        string.format('Rotation (degrees): %.2f  %.2f  %.2f', angles.X, angles.Y, angles.Z),
    }, '\n')
end

for _, name in {'ObjectInfo', 'Inspect', 'ori'} do
    Registry.Register({
        Name = name,
        Description = 'Show reference, position, content file, models, textures and script',
        Target = 'WorldObject',
        InspectTarget = true,
        Execute = ObjectInfo,
    })
end

for _, action in {'Disable', 'Enable'} do
    Register(action, action .. ' the selection or an active reference by ID', 'WorldObject',
        {Arg('reference', 'String', true)}, function(context, id)
            local target = if id then simulation:ResolvePlacement(id) else context.Target

            assert(target and target ~= context.Actor and target.Parent and target.Parent:IsA('Cell'),
                'Select a placed world object or supply its active reference ID')
            target:SetAttribute('Disabled', if action == 'Disable' then true else nil, true)
            return Inspect(target) .. (if action == 'Disable' then ' disabled' else ' enabled')
        end)
end

Register('GetDisabled', 'Check whether the target is disabled', 'WorldObject', {}, function(context)
    return if context.Target:GetAttribute('Disabled') then 1 else 0
end)

local function Stats(actor)
    Combat:Initialize(actor)
    return actor.Morrowind.Stats
end

local attributes = {'Strength', 'Intelligence', 'Willpower', 'Agility', 'Speed', 'Endurance', 'Personality', 'Luck'}
local vitals = {'Health', 'Magicka', 'Fatigue'}

local function ReadStat(actor, group, name)
    local stat = Stats(actor)[group][name]
    assert(stat, 'Target has no ' .. name .. ' stat')
    return stat
end

local function StatCommands(name, read, write, kind, target)
    local function Show(context)
        return name .. ' = ' .. tostring(read(context))
    end

    Register('Get' .. name, 'Read ' .. name, target or 'Actor', {}, Show)

    for _, action in {'Set', 'Mod'} do
        Register(action .. name, action .. ' ' .. name, target or 'Actor', {Arg('value', kind or 'Number')}, function(context, value)
            if action == 'Mod' then
                value += read(context)
            end

            write(context, value)
            return Show(context)
        end)
    end
end

for group, names in {Attributes = attributes, Skills = native.Skills} do
    for _, name in names do
        StatCommands(name, function(c)
            return ReadStat(c.Target, group, name).Base
        end, function(c, value)
            ReadStat(c.Target, group, name).Base = value
        end)
    end
end

for _, name in vitals do
    StatCommands(name, function(c)
        return Stats(c.Target)[name].Current
    end, function(c, value)
        local stat = Stats(c.Target)[name]
        if value > stat.Maximum then
            stat.Maximum = value
        end

        stat.Current = math.max(0, value)
    end)

    StatCommands('Max' .. name, function(c)
        return Stats(c.Target)[name].Maximum
    end, function(c, value)
        Stats(c.Target)[name].Maximum = value
    end)
end

StatCommands('Level', function(c)
    return Stats(c.Target).Level
end, function(c, value)
    Stats(c.Target).Level = value
end, 'Integer')

StatCommands('Disposition', function(c)
    return Crime.Disposition.GetBase(c.Actor, c.Target)
end, function(c, value)
    Crime.Disposition.SetBase(c.Actor, c.Target, value)
end, 'Integer', 'NPC')

Register('GetDerivedDisposition', 'Include disposition modifiers', 'NPC', {}, function(c)
    return Crime:GetDisposition(c.Actor, c.Target)
end)

for _, name in {'Fight', 'Flee', 'Alarm', 'Hello'} do
    StatCommands(name, function(c)
        return c.Target:GetAttribute(name) or native.Stats(c.Target)[name] or 0
    end, function(c, value)
        assert(c.Target ~= c.Actor and value >= 0 and value <= 100, 'Select an NPC or creature and use 0-100')
        local overrides = native.Load(c.Target, 'AISettings')
        overrides[name] = value
        native.Save(c.Target, 'AISettings', overrides, true)
        c.Target:SetAttribute(name, value, true)
    end, 'Integer')
end

StatCommands('Bounty', function(c)
    return c.Actor:GetAttribute('Bounty') or 0
end, function(c, value)
    assert(value >= 0, 'Expected nonnegative bounty')
    Crime:SetBounty(c.Actor, value)
end, 'Integer')

StatCommands('Reputation', function(c)
    return native.Load(c.Target, 'Reputation').Value or c.Target.Morrowind.Reputation or 0
end, function(c, value)
    native.Save(c.Target, 'Reputation', {Value = value}, true)
end, 'Integer')

Register('GetFactionRank', 'Read player rank (-1 for non-members)', nil, {Arg('faction')}, function(c, id)
    return Crime.Public.GetFactionRank(c.Actor, Record('Factions', id).RecordId) or -1
end)

Register('SetFactionRank', 'Set player rank (0-9), or -1 to leave', nil, {Arg('faction'), Arg('rank', 'Integer')}, function(c, id, rank)
    local faction = Record('Factions', id)
    Crime.Public.SetFactionRank(c.Actor, faction.RecordId, if rank == -1 then nil else rank)
end)

Register('AddSkillExperience', 'Add fractional skill ranks', 'Actor', {Arg('skill'), Arg('amount', 'Number')}, function(c, id, amount)
    for _, name in native.Skills do
        if string.lower(name) == string.lower(id) then
            assert(ReadStat(c.Target, 'Skills', name):AddExperience(amount), 'Cannot advance this skill')
            return
        end
    end

    error('Unknown skill')
end)

Register('Stats', 'Show vitals, level, and modified stats', 'Actor', {}, function(c)
    local stats = Stats(c.Target)
    local lines = {Inspect(c.Target), 'Level ' .. stats.Level}

    for _, name in vitals do
        table.insert(lines, string.format('%s %.2f/%.2f', name, stats[name].Current, stats[name].Maximum))
    end

    for group, names in {Attributes = attributes, Skills = native.Skills} do
        local values = {}

        for _, name in names do
            local stat = stats[group][name]
            if stat then
                table.insert(values, name .. ' ' .. stat.Modified)
            end
        end

        table.insert(lines, table.concat(values, ', '))
    end

    return table.concat(lines, '\n')
end)

local function Items(actor)
    assert(actor.Inventory, 'Target has no inventory')
    inventory:Resolve(actor.Inventory, actor:GetAttribute('Level') or 1)
    return actor.Inventory:GetItems()
end

local function Matches(item, id)
    return item.Id == id or (item.Record and string.lower(item.Record.RecordId) == string.lower(id))
end

local function Stack(actor, id)
    for _, item in Items(actor) do
        if Matches(item, id) then
            return item
        end
    end

    error('No such item in target inventory')
end

Register('Inventory', 'List stacks and instance IDs', 'Actor', {Arg('filter', 'String', true)}, function(c, filter)
    local lines = {}

    for _, item in Items(c.Target) do
        local itemText = Inspect(item)
        if not filter or string.lower(itemText):find(string.lower(filter), 1, true) then
            table.insert(lines, item.Count .. ' x ' .. itemText .. (if item.EquippedSlot then '  ' .. item.EquippedSlot else ''))
        end
    end

    return if #lines > 0 then table.concat(lines, '\n') else 'Empty'
end)

local itemArg = Arg('item')
local countArg = Arg('count', 'Integer', true)

Register('AddItem', 'Give an item by record ID', 'Actor', {itemArg, countArg}, function(c, id, count)
    local item = inventory:CreateItem(c.Target, string.lower(id), count or 1)
    assert(item, 'Expected an item record ID and positive count')
    return Inspect(item)
end)

Register('AddSoulGem', 'Give a filled soul gem', 'Actor', {Arg('creature'), Arg('miscellaneous'), countArg}, function(c, soul, gem, count)
    local creature = Record('Creatures', soul)
    assert(creature.Soul > 0, 'Creature has no soul')
    assert(string.lower(gem):match('^misc_soulgem_'), 'Expected a soul gem')
    local item = inventory:CreateItem(c.Target, string.lower(gem), count or 1, {Soul = creature.RecordId})
    assert(item, 'Invalid soul gem or count')
    return Inspect(item)
end)

Register('GetItemCount', 'Count all matching stacks', 'Actor', {itemArg}, function(c, id)
    local count = 0

    for _, item in Items(c.Target) do
        if Matches(item, id) then
            count += item.Count
        end
    end

    return count
end)

Register('RemoveItem', 'Remove an exact quantity across stacks', 'Actor', {itemArg, countArg}, function(c, id, count)
    local transfers = {}
    local remaining = count or 1
    assert(remaining > 0, 'Expected positive count')

    for _, item in Items(c.Target) do
        if Matches(item, id) then
            local take = math.min(item.Count, remaining)
            table.insert(transfers, {Item = item, Count = take})
            remaining -= take

            if remaining == 0 then
                break
            end
        end
    end

    assert(remaining == 0 and inventory:TransferItems(c.Target, transfers), 'Unable to remove that many items')
end)

for _, action in {'Equip', 'Unequip'} do
    Register(action, action .. ' a stack by record or instance ID', 'Actor', {itemArg}, function(c, id)
        local item = Stack(c.Target, id)
        local slots = native.Equipment.GetSlots(item, native.Enum)
        local slot = item.EquippedSlot or native.Equipment.PreferredSlot(c.Target.Equipment, slots)
        assert(slot and inventory:Execute(c.Target, action, item, nil, nil, slot), 'Equipment change refused')
    end)
end

for _, key in {'Condition', 'Charge'} do
    Register('Set' .. key, 'Change first matching stack or specify a stack ID', 'Actor', {itemArg, Arg('value', 'Integer')}, function(c, id, value)
        local item = Stack(c.Target, id)
        inventory:SetItemState(item, {[key] = value})
        return key .. ' = ' .. item[key]
    end)
end

Register('AddSpell', 'Learn a spell', 'Actor', {Arg('spell')}, function(c, id)
    assert(Combat.Magic.Service:LearnSpell(c.Target, Record('Spells', id)), 'Cannot learn spell or already known')
end)

Register('RemoveSpell', 'Forget a learned spell', 'Actor', {Arg('spell')}, function(c, id)
    assert(Combat.Magic.Service:ForgetSpell(c.Target, Record('Spells', id)), 'Cannot forget this spell')
end)

Register('Cast', 'Have the player cast at the target', 'WorldObject', {Arg('spell')}, function(c, id)
    assert(Combat.Magic.Service:Cast(c.Actor, c.Target, Record('Spells', id).RecordId), 'Cast refused')
end)

Register('Effects', 'Show active effects', 'Actor', {}, function(c)
    local lines = {}

    for _, effect in c.Target.Morrowind.ActiveEffects or {} do
        table.insert(lines, string.format('%s %s  %.2f  %.1fs', effect.Id, effect.Stat or '', effect.Power, effect.Remaining))
    end

    return if #lines > 0 then table.concat(lines, '\n') else 'No active effects'
end)

Register('Dispel', 'Remove temporary effects', 'Actor', {}, function(c)
    for key, effect in native.Load(c.Target) do
        if key:match('^Effect') and effect.Remaining then
            Combat.Magic:Remove(c.Target, key, effect)
        end
    end
end)

StatCommands('TimeScale', function()
    return time:GetTime().TimeScale
end, function(_, value)
    time:SetTimeScale(value)
end)

StatCommands('GameHour', function()
    return time:GetTime().Hour
end, function(_, value)
    assert(value >= 0 and value < 24, 'Expected hour in [0, 24)')
    local delta = (value - time:GetTime().Hour) % 24
    assert(delta == 0 or time:PassTime('Console', delta), 'Time change refused')
end)

for _, name in {'Pos', 'Rot'} do
    Register('Get' .. name, 'Read coordinates or rotation (degrees)', 'WorldObject', {Arg('axis', 'String', true)}, function(c, axis)
        local point = if name == 'Pos' then c.Target.Position else c.Target.Rotation:ToEulerAngles() * (180 / math.pi)

        if axis then
            assert(axis:match('^[xyzXYZ]$'), 'Expected x, y or z')
            return point[string.upper(axis)]
        end

        return string.format('X %.2f  Y %.2f  Z %.2f', point.X, point.Y, point.Z)
    end)
end

local function Travel(c, cell, point, yaw)
    assert(simulation:TeleportPlayer(c.Player, cell, point, math.rad(yaw or 0)), 'No valid destination in ' .. cell)
    return cell
end

local xyz = {Arg('x', 'Number'), Arg('y', 'Number'), Arg('z', 'Number'), Arg('yaw', 'Number', true)}

Register('Position', 'Move in this cell (yaw in degrees)', 'Actor', xyz, function(c, x, y, z, yaw)
    local point = Vector3.new(x, y, z)

    if c.Target == c.Actor then
        return Travel(c, c.Actor.Parent.Id:gsub('^cell:', ''), point, yaw)
    end

    assert(not yaw and simulation:RelocateActor(c.Target, point), 'Use x y z for a non-player actor')
end)

Register('PositionCell', 'Move player to coordinates in a cell', nil, {Arg('cell'), table.unpack(xyz)}, function(c, cell, x, y, z, yaw)
    return Travel(c, cell, Vector3.new(x, y, z), yaw)
end)

local function Exterior(c, x, y)
    assert(math.abs(x) <= 120 and math.abs(y) <= 120, 'Grid outside supported world bounds')
    return Travel(c, string.format('Esm3ExteriorCell:%d:%d', x, y))
end

Register('COE', 'Center on exterior grid cell', nil, {Arg('x', 'Integer'), Arg('y', 'Integer')}, Exterior)
Register('COC', 'Travel to a named cell', nil, {Arg('cell')}, function(c, id)
    local cell = Records.Cells:Get(id)

    if not cell then
        for _, candidate in Records.Cells:GetAll() do
            if string.lower(candidate.Name) == string.lower(id) then
                cell = candidate
                break
            end
        end
    end

    assert(cell, 'Unknown cell')
    if not cell.IsInterior then
        return Exterior(c, cell.GridX, cell.GridY)
    end

    return Travel(c, cell.RecordId)
end)

Register('PlaceAtPC', 'Spawn NPC, creature or container. Direction 0/1/2/3 = forward/back/left/right', nil,
    {Arg('spawn'), countArg, Arg('distance', 'Number', true), Arg('direction', 'Integer', true)}, function(c, id, count, distance, direction)
        local transform = c.Actor.Transform
        local forward = transform.ForwardVector
        local right = transform.RightVector
        local offset = ({forward, -forward, -right, right})[(direction or 0) + 1]
        count = count or 1
        assert(offset and count >= 1 and count <= 32, 'Expected 1-32 objects and direction 0-3')
        local position = c.Actor.Position + offset * (distance or 128)
        local object

        for i = 1, count do
            object = Combat.ActorService:Spawn(c.Actor.Parent, string.lower(id), position + right * ((i - 1) * 64))
        end

        return Inspect(object)
    end)
