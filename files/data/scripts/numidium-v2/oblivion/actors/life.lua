local Life = {}
Life.__index = Life

function Life.new(actor)
    return setmetatable({Actor = actor, Pages = actor.World.Services.PersistenceService}, Life)
end

-- A condition can run on thousands of distant placements. Read only the
-- current snapshot without binding a live object or allocating components.
function Life.ReadDead(world, reference)
    local snapshot = world.Bridge:Snapshot(reference)
    return snapshot and snapshot.Dead
end

function Life:IsDead()
    local actor = self.Actor
    if actor.Object and actor.Object.IsValid then
        return actor.Object.Life.IsDead == true
    end
    return Life.ReadDead(actor.World, actor.Reference)
end

function Life:Health()
    local actor = self.Actor
    if actor.Object and actor.Object.IsValid then
        return actor.Object.Life.Health
    end
    local snapshot = actor:Snapshot()
    return snapshot and snapshot.Health
end

function Life:IsEssential()
    local record = self.Actor.Record
    if record then
        local override = self.Pages:Get('World', nil, 'OBEssential', record.RecordId)
        return if override == nil then record.Essential else override
    end
end

-- Both essential overrides and historical counts belong to a base record.
function Life.SetEssential(world, id, enabled)
    world.Services.PersistenceService:Set('World', nil, 'OBEssential', id, enabled)
    for _, actor in world.Active do
        if actor.Object.IsValid and actor.Record.RecordId == id then
            ObjectFields.Write(actor.Object, ObjectFields.Life.IsEssential, enabled)
        end
    end
end

function Life.DeathCount(world, key)
    return world.Services.PersistenceService:Get('World', nil, 'OBDeathCounts', key) or 0
end

function Life:CountDeath()
    local actor = self.Actor
    local key = actor.Record.RecordId
    self.Pages:Set('World', nil, 'OBDeathCounts', key, Life.DeathCount(actor.World, key) + 1)
end

function Life:Maximum()
    local actor = self.Actor
    return (actor.Object and actor.Object.Life.MaxHealth) or math.max(1, actor.Record and actor.Record.BaseHealth or 1)
end

-- An actor's gameplay cylinder is replaced by the articulated collision in
-- the same skeleton the client skins. The physics server owns the final pose.
function Life:UpdateRagdoll(dead)
    local actor = self.Actor
    if actor.Form == 0x14 then
        return
    end
    local creature = actor.Record:IsA('TES4CreatureRecord')
    local model = if creature then actor.Record.Model else ActorAnimation.Skeleton
    local scale = (actor:Get('Scale') or 1) * (if creature then actor.Record.BaseScale else 1)
    actor.Object:SetAttribute('RagdollUnavailable', nil, false)
    actor.Object:SetAttribute('RagdollModel', if dead then model else nil, false)
    actor.Object:SetAttribute('RagdollScale', if dead then scale else nil, false)
end

function Life:ObserveDeath()
    local dead = self:IsDead()
    if dead and not self.WasDead then
        self:CountDeath()
    end
    self:UpdateRagdoll(dead)
    self.WasDead = dead
end

function Life:Initialize()
    local object = self.Actor.Object
    local maximum = self:Maximum()
    ObjectFields.Write(object, ObjectFields.Life.IsEssential, self:IsEssential())
    ObjectFields.Write(object, ObjectFields.Life.MaxHealth, maximum)
    if not self:Health() then
        ObjectFields.Write(object, ObjectFields.Life.Health, if self:IsDead() then 0 else maximum)
    end

    -- Seeing an authored corpse or restoring a save is not a new kill.
    self.WasDead = self:IsDead()
    if self.WasDead then
        self:UpdateRagdoll(true)
    end
    object.Life:GetPropertyChangedSignal('IsDead'):Connect(function()
        if object.IsValid then
            self:ObserveDeath()
        end
    end)
end

function Life:Damage(amount)
    local health = math.max(0, (self:Health() or 1) - amount)
    ObjectFields.Write(self.Actor.Object, ObjectFields.Life.Health, health)
end

local function SetDistant(actor, dead, health, deadline)
    local world = actor.World
    return world.Services.ReferenceService:SetActorLife(tostring(actor.Form), dead, health, deadline,
        world.Bridge:Listener())
end

function Life:Kill(killer)
    local actor = self.Actor
    actor:Observe()
    if self:IsDead() then
        return true
    end

    local world = actor.World
    local object = actor.Object
    local essential = self:IsEssential()
    local deadline = if essential then (world.Clock:GetAttribute('Seconds') or 0) + 5 else nil
    local filter = world.Bridge:Filter(killer)
    if not object then
        if not SetDistant(actor, not essential, if essential then 1 else 0, deadline) then
            return false
        end
        if not essential then
            self:CountDeath()
            if actor.Record.ScriptId then
                self.Pages:Set('World', nil, 'OBPendingDeath', actor.Id, filter or '')
            end
        end
        return true
    end

    actor.Combat:Stop()
    ObjectFields.Write(object, ObjectFields.Life.Health, if essential then 1 else 0)
    ObjectFields.Write(object, ObjectFields.Life.IsKnockedDown, essential or nil)
    ObjectFields.Write(object, ObjectFields.Life.RecoverAt, deadline)
    if not essential then
        ObjectFields.Write(object, ObjectFields.Life.IsDead, true)
        if actor.Observed then
            self:ObserveDeath()
        end
        BoundEquipment.Remove(actor)
        world.Bridge:Emit(actor, 'OnDeath', filter)
    end
    return true
end

function Life:Resurrect()
    local actor = self.Actor
    actor:Observe()
    if not self:IsDead() then
        return true
    end

    local object = actor.Object
    if object then
        actor.Combat:Stop()
        ObjectFields.Write(object, ObjectFields.Life.Health, self:Maximum())
        ObjectFields.Write(object, ObjectFields.Life.IsKnockedDown, nil)
        ObjectFields.Write(object, ObjectFields.Life.RecoverAt, nil)
        ObjectFields.Write(object, ObjectFields.Life.IsDead, nil)
        self.WasDead = false
        BoundEquipment.Apply(actor)
    elseif not SetDistant(actor, false, self:Maximum()) then
        return false
    end
    if actor.Record and actor.Record.ScriptId then
        self.Pages:Set('World', nil, 'OBPendingDeath', actor.Id, nil)
    end
    return true
end

function Life:Update(now)
    if (self:Health() or 1) <= 0 then
        self:Kill()
        return false
    end

    local object = self.Actor.Object
    local recover = self.Actor.Object.Life.RecoverAt
    if recover and now >= recover then
        ObjectFields.Write(object, ObjectFields.Life.IsKnockedDown, nil)
        ObjectFields.Write(object, ObjectFields.Life.RecoverAt, nil)
        ObjectFields.Write(object, ObjectFields.Life.Health, self:Maximum())
    end
    return not recover
end

return table.freeze(Life)
