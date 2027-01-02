-- One registry per server simulation. The player FormID is relative to the
-- current listener, so live actors are keyed by object identity, never by FormID.
local Actors = {}
Actors.__index = Actors

local Actor = {}
Actor.__index = Actor

function Actors.new(services, bridge, clock, simulation, move, vector)
    local self = setmetatable({}, Actors)
    BoundEquipment.Register(services.ItemService)
    self.Services = services
    self.Bridge = bridge
    self.Clock = clock
    self.Vector = vector
    self.Simulation = simulation
    self.Move = move
    self.Speed = ActorMovement.CreateSpeed(services.RecordService)
    self.Active = {}
    self.Players = {}
    self.Live = setmetatable({}, {__mode = 'v'})
    return self
end

function Actor.new(world, ref, record)
    local self = setmetatable({}, Actor)
    self.World = world
    self.Reference = ref
    self.Object = ref.Object
    self.Record = record
    self.Form = ref.Form
    self.Id = ref.Id
    self.Life = ActorLife.new(self)
    self.Attributes = ActorAttributes.new(self)
    self.Skills = ActorSkills.new(self)
    self.Factions = ActorFactions.new(self)
    self.Combat = ActorCombat.new(self)
    self.Movement = ActorMovement.new(self)
    self.AI = ActorAI.new(self)
    return self
end

function Actors:Resolve(reference)
    if not reference then
        return nil
    end

    local ref = self.Bridge:Resolve(reference)
    local object = ref and ref.Object
    if object and object.IsValid then
        if not object:IsA('Actor') then
            return nil
        end
        local actor = self.Live[object.Id]
        if not actor or actor.Object ~= object then
            actor = Actor.new(self, ref, object.Record)
            self.Live[object.Id] = actor
            if ref.Form == 0x14 then
                self.Players[object.Id] = actor
            end
        end
        return actor
    end

    -- Never retain a distant snapshot across mutations, streaming or listeners.
    local snapshot = ref and self.Bridge:Snapshot(ref)
    if snapshot and snapshot.Dead ~= nil then
        local record = self.Services.RecordService:GetRecord(snapshot.RecordId)
        if record then
            return Actor.new(self, {Id = ref.Id, Form = ref.Form}, record)
        end
    end
    return nil
end

function Actors:Player(object)
    return self:Resolve({Id = 'player', Form = 0x14, Object = object})
end

function Actor:Snapshot()
    return self.World.Bridge:Snapshot(self.Reference)
end

function Actor:Get(name)
    if self.Object and self.Object.IsValid then
        return self.Object:GetAttribute(name)
    end
    return nil
end

function Actor:HasItem(id)
    local inventory = self.Object.Inventory
    if inventory then
        if not inventory.IsResolved then
            self.World.Services.InventoryService:Resolve(inventory)
        end
        for _, item in inventory:GetItems() do
            if item.Record.RecordId == id and item.Count > 0 then
                return true
            end
        end
    end
    return false
end

function Actor:Observe()
    if self.Observed or not self.Object or self.Form == 0x14 then
        return
    end
    self.Observed = true
    self.Life:Initialize()
    if not self.Life:IsDead() then
        BoundEquipment.Apply(self)
        if self.Object.Combat.IsInCombat then
            self.Combat:Ready()
        end
    end
    self.AI:RestoreFlags()
end

function Actors:Update(delta)
    local players = self.Services.PlayerService:GetPlayers()
    for id, actor in self.Players do
        if not actor.Object.IsValid then
            self.Players[id] = nil
        elseif actor.Combat.Cooldown then
            actor.Combat:UpdatePlayer(delta)
        end
    end
    for _, actor in self.Active do
        if actor.Object.IsValid then
            actor.AI:Update(players, delta)
        end
    end

    -- Run attacks after package movement, preserving the original tick order.
    local now = self.Clock:GetAttribute('Seconds') or 0
    for _, actor in self.Active do
        if actor.Object.IsValid and not actor.Object.IsDisabled and not actor.Life:IsDead() then
            if actor.Life:Update(now) then
                actor.Combat:Update(delta)
            end
        end
    end
end

return table.freeze(Actors)
