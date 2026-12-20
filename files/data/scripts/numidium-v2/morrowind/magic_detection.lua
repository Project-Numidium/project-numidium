-- SERVER. Only marker kinds and horizontal positions leave the simulation.
local MagicDetection = {}
MagicDetection.__index = MagicDetection

local updateInterval = 0.25
local unitsPerFoot = 22
local detectionKinds = {
    DetectAnimal = 'Animal',
    DetectKey = 'Key',
    DetectEnchantment = 'Enchantment',
}

function MagicDetection.new(native, simulation, records, enum, rules)
    local self = setmetatable({}, MagicDetection)
    self.Native = native
    self.Simulation = simulation
    self.Records = records
    self.Enum = enum
    self.Rules = rules
    self.Timer = 0
    self.Last = setmetatable({}, {__mode = 'k'})
    self.Event = native.ReplicationService:CreateEvent('Numidium.DetectionMarkers')

    -- The first simulation tick may have preceded the client's map subscription.
    self.Event.OnServerEvent:Connect(function(player)
        if player.Actor then
            self.Last[player.Actor] = nil
        end
    end)

    return self
end

function MagicDetection:ApplyTravelEffect(actor, effect)
    local player = self.Native.PlayerForActor(actor)
    local cell = actor.Parent

    if not player or not cell or actor:GetAttribute('TeleportDisabled') then
        return
    end

    if effect == 'Mark' then
        local position = actor.Position
        local forward = actor.Transform.ForwardVector

        self.Native.Save(actor, 'Mark', {
            Cell = cell.Name,
            Exterior = cell:GetAttribute('GridX') ~= nil,
            X = position.X,
            Y = position.Y,
            Z = position.Z,
            Yaw = math.atan2(forward.X, forward.Y),
        }, true)
    else
        local mark = self.Native.Load(actor, 'Mark')

        if mark.Cell then
            local position = self.Native.Vector3.new(mark.X, mark.Y, mark.Z)
            self.Simulation:TeleportPlayer(player, mark.Cell, position, mark.Yaw)
        end
    end

    self.Timer = 0
end

local function AddConstantEffects(ranges, effects)
    for _, effect in effects do
        local kind = detectionKinds[effect.EffectId]

        if kind then
            ranges[kind] += effect.Min or 0
        end
    end
end

function MagicDetection:GetRanges(actor)
    local ranges = {}

    -- Timed modifiers are already accumulated by Magic:Modify.
    for effect, kind in detectionKinds do
        ranges[kind] = actor:GetAttribute(effect) or 0
    end

    for _, source in self.Rules.ConstantEffects(self.Records, self.Enum, actor) do
        AddConstantEffects(ranges, source.Effects)
    end

    for kind, feet in ranges do
        ranges[kind] = feet * unitsPerFoot
    end

    return ranges
end

local function CheckRecord(found, record)
    if not record then
        return
    end

    if record.IsKey then
        found.Key = true
    end

    if record.EnchantmentId and record.EnchantmentId ~= '' then
        found.Enchantment = true
    end
end

function MagicDetection:CheckContents(actor, object, found)
    local inventory = object.Inventory

    if inventory and not self.Native.CanInteract(actor, inventory) then
        return
    end

    if inventory and inventory.IsResolved then
        for _, item in inventory:GetItems() do
            if item.Count > 0 and self.Native.CanInteract(actor, item) then
                CheckRecord(found, item.Record)
            end
        end

        return
    end

    -- Inspect authored contents without rolling leveled loot or opening the container.
    local record = object.Record
    local records = self.Records

    for _, entry in (record and record.Contents) or {} do
        local id = entry.RecordId
        local item = records.Miscellaneous:Get(id) or records.Weapons:Get(id) or records.Clothing:Get(id)
            or records.Armor:Get(id) or records.Books:Get(id)

        CheckRecord(found, item)
    end
end

local function AddMarker(markers, kind, position)
    -- One unit is well below a map pixel. Ignore smaller movement between ticks.
    table.insert(markers, string.format('%s %d %d\n', kind, math.round(position.X), math.round(position.Y)))
end

function MagicDetection:Detect(actor, object, ranges, markers)
    if actor == object or object:GetAttribute('Disabled') or not self.Native.CanInteract(actor, object) then
        return
    end

    local position = object.Position
    local distance = (actor.Position - position).Magnitude
    local animalType = if actor:GetAttribute('Werewolf') then 'NPC' else 'Creature'

    if distance < ranges.Animal and object:IsA(animalType) and not object:GetAttribute('Dead') then
        AddMarker(markers, 'Animal', position)
    end

    if distance >= math.max(ranges.Key, ranges.Enchantment) then
        return
    end

    local found = {}

    if object:IsA('Item') and object.Count > 0 then
        CheckRecord(found, object.Record)
    elseif object:IsA('Container') or object:IsA('Actor') then
        self:CheckContents(actor, object, found)
    end

    -- A holder contributes at most one marker per kind, regardless of stack counts.
    for kind in found do
        if distance < ranges[kind] then
            AddMarker(markers, kind, position)
        end
    end
end

function MagicDetection:Collect(actor, cell, objects)
    local markers = {}
    local exterior = cell:GetAttribute('GridX') ~= nil
    local mark = self.Native.Load(actor, 'Mark')

    if mark.Cell == cell.Name or (exterior and mark.Exterior) then
        AddMarker(markers, 'Mark', mark)
    end

    local ranges = self:GetRanges(actor)
    local radius = math.max(ranges.Animal, ranges.Key, ranges.Enchantment)

    if radius <= 0 then
        return markers
    end

    local cells = {cell}

    if exterior then
        for _, other in objects do
            if other ~= cell and other:IsA('Cell') and other:GetAttribute('GridX') ~= nil then
                table.insert(cells, other)
            end
        end
    end

    for _, object in self.Simulation:GetObjectsInRadius(actor.Position, radius, cells) do
        self:Detect(actor, object, ranges, markers)
    end

    table.sort(markers)
    return markers
end

function MagicDetection:Publish(actor, cell, markers)
    local previous = self.Last[actor]
    local snapshot = table.concat(markers)

    if snapshot == '' and (not previous or previous.Data == '') then
        return
    end

    if previous and previous.Cell == cell.Id and previous.Data == snapshot then
        return
    end

    local player = self.Native.PlayerForActor(actor)

    if not player then
        return
    end

    -- Keep each string within the remote event limit. Commit only the final batch on CLIENT.
    local batch = ''
    local first = true

    for _, marker in markers do
        if #batch + #marker > 512 then
            -- If the event queue is full, retry the entire snapshot next tick.
            if not pcall(self.Event.FireClient, self.Event, player, cell.Id, batch, first, false) then
                return
            end

            first = false
            batch = ''
        end

        batch ..= marker
    end

    if pcall(self.Event.FireClient, self.Event, player, cell.Id, batch, first, true) then
        self.Last[actor] = {Cell = cell.Id, Data = snapshot}
    end
end

function MagicDetection:Step(delta, players, objects)
    self.Timer -= delta

    if self.Timer > 0 then
        return
    end

    self.Timer = updateInterval

    for _, actor in players do
        local cell = actor.Parent

        if cell then
            local markers = if actor:GetAttribute('Dead') then {} else self:Collect(actor, cell, objects)
            self:Publish(actor, cell, markers)
        end
    end
end

return table.freeze(MagicDetection)
