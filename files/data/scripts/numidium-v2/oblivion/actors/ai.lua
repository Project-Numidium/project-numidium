-- Evaluate PKID in plugin priority order. Reuse the selected package until the
-- next evaluation so pathfinding and OnPackageDone have a stable identity.
local AI = {}
AI.__index = AI

function AI.new(actor)
    return setmetatable({Actor = actor, Bridge = actor.World.Bridge, Pages = actor.World.Services.PersistenceService}, AI)
end

function AI:Evaluate()
    self.ReevaluateAt = nil
end

local flags = {
    Ghost = {Page = 'OBGhost', Field = ObjectFields.Life.IsGhost},
    Unconscious = {Page = 'OBUnconscious', Field = ObjectFields.AI.IsUnconscious},
    IgnoreFriendlyHits = {Page = 'OBFriendlyHits', Field = ObjectFields.Combat.IgnoresFriendlyHits},
}

function AI:RestoreFlags()
    for _, flag in flags do
        local value = self.Pages:Get('World', nil, flag.Page, self.Actor.Id)
        if value ~= nil then
            ObjectFields.Write(self.Actor.Object, flag.Field, value)
        end
    end
end

function AI:SetFlag(name, value)
    local actor = self.Actor
    if actor.Object then
        ObjectFields.Write(actor.Object, flags[name].Field, value)
    end
    if actor.Form ~= 0x14 then
        self.Pages:Set('World', nil, flags[name].Page, actor.Id, value)
    end
end

local find, follow, escort, travel, activate, dialogue = 0, 1, 2, 6, 8, 9
local nearReference, currentLocation, editorLocation = 0, 2, 3
local headingMarker = 'oblivion.esm:0x34'
local activationReach = 160
local facingCone = math.cos(math.rad(45))

local monthLengths = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31}

function AI.Scheduled(clock, package)
    local month = clock:GetAttribute('Month')
    local date = clock:GetAttribute('Day')
    local hour = clock:GetAttribute('Hour')
    local days = clock:GetAttribute('DaysPassed')
    local start = package.Hour or -1
    if start >= 0 then
        local elapsed = (hour - start) % 24
        if (package.Duration or 0) > 0 and elapsed >= package.Duration then
            return false
        end
        if hour < start then
            days -= 1
            date -= 1
            if date == 0 then
                month = (month - 2) % 12 + 1
                date = monthLengths[month]
            end
        end
    end
    local m = package.Month or -1
    if m >= 0 and m ~= month - 1 and m ~= 12 + math.floor(((month - 3) % 12) / 3) then
        return false
    end
    if (package.Date or 0) > 0 and package.Date ~= date then
        return false
    end
    local day = (days - 1) % 7
    local w = package.Weekday or -1
    return w < 0 or w == day or (w == 7 and day >= 1 and day <= 5) or (w == 8 and (day == 0 or day == 6))
        or (w == 9 and day % 2 == 1) or (w == 10 and (day == 2 or day == 4))
end

function AI:Select()
    local actor = self.Actor
    local revision = self.Bridge:PackageRevision()
    local now = actor.World.Clock:GetAttribute('Seconds') or 0
    if self.Revision == revision and now < (self.ReevaluateAt or 0) and self.Listener == self.Bridge:Listener() then
        return self.Package
    end
    self.Revision = revision
    local previous = self.Package
    self.Listener = self.Bridge:Listener()
    self.ReevaluateAt = now + 1
    -- Must Complete travel packages retain their destination even if a
    -- concurrent quest fragment makes a higher-priority Find eligible.
    if previous and previous.PackageType == travel and bit32.btest(previous.PackageFlags or 0, 4)
        and self.Pages:Get('World', nil, 'OBPackages', actor.Id) ~= previous.RecordId then
        return previous
    end
    local selected
    for _, key in (actor.Record or actor.Object.Record).PackageIds or {} do
        local package = actor.World.Services.RecordService:GetRecord(key)
        local target = package and package.TargetForm and self.Bridge:Resolve(package.TargetForm)
        if package and AI.Scheduled(actor.World.Clock, package) and self.Bridge:Matches(package, actor, target) then
            selected = package
            break
        end
    end
    self.Package = selected
    if actor.Object.AI.CurrentPackageId ~= (selected and selected.RecordId) then
        ObjectFields.Write(actor.Object, ObjectFields.AI.CurrentPackageId, selected and selected.RecordId)
    end
    if selected and (not previous or selected.RecordId ~= previous.RecordId) then
        self.Origin = actor.Object.Position
        self.Following = false
    end
    if previous and (not selected or selected.RecordId ~= previous.RecordId) then
        self.Pages:Set('World', nil, 'OBPackages', actor.Id, nil)
        self.Bridge:Emit(actor, 'OnPackageChange', previous.RecordId)
    end
    return self.Package
end

function AI.IsGreeting(package)
    return package.PackageType == dialogue and package.TargetForm == 0x14
end

local function Range(value, fallback)
    return if value and value > 0 then value else fallback
end

local function Approach(actor, target, delta, distance)
    if not target or not target.Object or target.Object.Parent ~= actor.Object.Parent then
        return false
    end
    return actor.Movement:Walk(target.Id, delta, target.Object.Position, distance, true)
end

function AI:Destination(package)
    if package.LocationType == nearReference then
        return self.Bridge:Position({Id = package.LocationId, Form = package.LocationForm})
    elseif package.LocationType == currentLocation then
        return self.Origin
    elseif package.LocationType == editorLocation then
        return self.Home
    end
end

function AI:Finish(package)
    local actor = self.Actor
    if self.Pages:Get('World', nil, 'OBPackages', actor.Id) ~= package.RecordId then
        self.Pages:Set('World', nil, 'OBPackages', actor.Id, package.RecordId)
        self.Bridge:Emit(actor, 'OnPackageDone', package.RecordId)
        self.ReevaluateAt = nil
    end
end

function AI:ArrivalHeading(package, yaw)
    if yaw ~= nil then
        local marker = self.Bridge:Snapshot({Form = package.LocationForm})
        if marker and marker.RecordId == headingMarker then
            return yaw
        end
    end
end

function AI:AdvanceActivation(package, target, delta, point, yaw, radius)
    local actor = self.Actor
    local object = target and target.Object
    if not object or not object.IsValid or object.IsDisabled or object.Parent ~= actor.Object.Parent then
        return
    end

    local movement = actor.Movement
    local position = actor.Object.Position
    local offset = object.Position - position
    if point and (point - position).Magnitude >= radius then
        movement:Walk(package.RecordId, delta, point, radius, false, object)
        return
    end

    -- A standing marker and the thing being activated are separate references.
    -- If the edge of the arrival area is obstructed, move closer to its center.
    -- Without a marker, test reach from the eyes instead of trying to walk
    -- the actor's feet to the height of a switch.
    local horizontal = math.sqrt(offset.X * offset.X + offset.Y * offset.Y)
    if horizontal > activationReach or not movement:CanReach(object, activationReach) then
        movement:Walk(package.RecordId, delta, point or object.Position, math.min(radius, 16), not point, object)
        return
    end
    movement.Route = nil

    local heading = self:ArrivalHeading(package, yaw)
    -- Keep the authored pose when the target is in front. A moved target
    -- outside that cone takes priority over a stale marker orientation.
    if heading and offset.X * math.sin(heading) + offset.Y * math.cos(heading) >= horizontal * facingCone then
        if not movement:FaceHeading(heading, delta) then
            return
        end
    elseif horizontal > 0 then
        local remaining = movement:Turn(object.Position, delta, 90)
        if not remaining or remaining > math.rad(5) then
            return
        end
    end
    if self:Interact(target) then
        self:Finish(package)
    end
end

function AI:Interact(target)
    local actor = self.Actor
    local object = target.Object

    if object:IsA('Door') then
        return actor.Movement:UseDoor(object) ~= nil
    elseif object:IsA('Item') then
        -- The inventory service checks reach and dispatches OnActivate before pickup.
        return actor.World.Services.InventoryService:Execute(actor.Object, 'Pickup', object, object.Count)
    elseif self.Bridge:Activate(actor, target) and object.IsValid and object:IsA('Activator')
        and object.DefaultAction == 'Open' and not object.IsMoving then
        object.IsOpen = true
    end
    return true
end

function AI:Advance(package, delta)
    local actor = self.Actor
    if not package or self.Pages:Get('World', nil, 'OBPackages', actor.Id) == package.RecordId then
        return
    end
    local kind = package.PackageType
    local target = package.TargetForm and self.Bridge:Resolve(package.TargetForm)
    if AI.IsGreeting(package) then
        local player = self.Bridge:Listener()
        if self.Bridge:CanTalk(player, actor) and not player.Dialogue.SpeakerFormId
            and Approach(actor, target, delta, Range(package.TargetRadius, 100)) then
            actor.Movement:Turn(player.Position, delta, 90)
            self.Bridge:Greet(actor, player, package)
        end
        return
    end

    local point, yaw = self:Destination(package)
    local radius = Range(package.LocationRadius, 46)
    local spacing = Range(package.TargetRadius, 128)
    if kind == find then
        if not target or not target.Object or target.Object.IsDisabled or target.Object.Parent ~= actor.Object.Parent then
            return
        end

        if target.Object:IsA('Actor') then
            local other = actor.World:Resolve(target)
            if other.Life:IsDead() then
                self:Finish(package)
            elseif actor.Factions:IsHostileTo(other) then
                actor.Combat:Start(other)
            elseif Approach(actor, target, delta, spacing) then
                if actor.Object:IsA('NPC') and target.Object:IsA('NPC') and target.Form ~= 0x14 then
                    -- Busy partners retry. A matching greeting keeps Find active
                    -- until the last linked response finishes.
                    if self.Bridge:AwaitExchange(actor, target) then
                        return
                    end
                end
                self:Finish(package)
            end
        elseif Approach(actor, target, delta, spacing) and self:Interact(target) then
            self:Finish(package)
        end
        return
    elseif kind == follow or kind == escort then
        if not target or not target.Object or target.Object.Parent ~= actor.Object.Parent then
            return
        end
        local separation = (actor.Object.Position - target.Object.Position).Magnitude
        if kind == follow then
            -- A follow location terminates the procedure. Until the leader
            -- reaches it, navigate to the live reference, never a future package.
            if not point or (point - target.Object.Position).Magnitude > radius + spacing then
                if separation > spacing + 12 or self.Following then
                    self.Following = not Approach(actor, target, delta, spacing)
                end
                return
            end
        elseif separation > spacing + 48 then
            actor.Movement:Turn(target.Object.Position, delta, 90)
            return
        end
    elseif kind == activate then
        return self:AdvanceActivation(package, target, delta, point, yaw, radius)
    elseif kind ~= travel then
        self.Bridge:Unsupported(package, actor)
        return
    end

    if not point or not actor.Movement:Walk(package.RecordId, delta, point, radius) then
        return
    end
    if kind == travel then
        local heading = self:ArrivalHeading(package, yaw)
        if heading and not actor.Movement:FaceHeading(heading, delta) then
            return
        end
    end
    self:Finish(package)
end

-- Only the closest eligible listener drives this actor's package.
function AI:Update(participants, delta)
    local actor = self.Actor
    local object = actor.Object
    if actor.Object.IsDisabled or actor.Life:IsDead() or actor.Object.AI.IsUnconscious
        or actor.Object.Combat.IsInCombat or actor.Object.Life.IsKnockedDown or not actor.Record.PackageIds then
        return
    end

    local conversation = actor.Reference.Conversation
    if conversation and conversation.IsValid then
        return
    end

    local nearest, distance = nil, math.huge
    for _, participant in participants do
        local player = participant.Actor
        if player.Parent == object.Parent and player.CharacterName then
            local range = (player.Position - object.Position).Magnitude
            if range < distance then
                nearest, distance = player, range
            end
        end
    end

    if nearest then
        self.Home = self.Home or object.Position
        self.Bridge:RunPackage(self, nearest, delta)
    end
end

return table.freeze(AI)
