-- Only a private world may advance its clock for a single player's request.
local combat, simulation, crime, records, Vector3, Recovery = ...
local native = combat.Native
local time = native.TimeService
local settings = native.Settings
local recovery = Recovery.new(combat)

local Rest = {}
Rest.__index = Rest

function Rest.new()
    local self = setmetatable({}, Rest)
    self.Channel = native.ReplicationService:CreateEvent('Numidium.Rest')
    self.Revision = 0

    self.Channel.OnServerEvent:Connect(function(player, action, revision, ...)
        self:Request(player, action, revision, ...)
    end)

    time.TimePassed:Connect(function(source, hours)
        recovery:Advance(source, hours)

        if source == 'Rest' and self.Session == nil then
            native.Services.PersistenceService:RequestAutosave()
        end
    end)

    time.PausedStep:Connect(function(delta)
        local success, message = pcall(self.Step, self, delta)

        if not success then
            self:Finish()
            print('Rest interrupted by script error', message)
        end
    end)

    return self
end

local processingRange = 7168

local function EnemiesNearby(player, actor)
    local exterior = actor.Parent.Id:match('^cell:Esm3ExteriorCell:')
    local identity = native.Identity(actor)
    local knownWerewolf = native.ReadGlobal(player, 'pcknownwerewolf') or 0

    for _, other in native.Active() do
        if other == actor or not other:IsA('Actor') or other:GetAttribute('Dead') or other:GetAttribute('Disabled') then
            continue
        end

        if other.Parent ~= actor.Parent and not (exterior and other.Parent and other.Parent.Id:match('^cell:Esm3ExteriorCell:')) then
            continue
        end

        if combat.Distance(actor, other) > processingRange or not native.CanInteract(actor, other) then
            continue
        end

        -- Swims, without the bipedal, flight or walking flags.
        if other:IsA('Creature') and other.Record and bit32.band(other.Record.Flags or 0, 0x71) == 0x10 then
            continue
        end

        local target = other:GetAttribute('Target')
        local follower = other:GetAttribute('Package') == 'Follow' and (target == identity or target == 'player')

        if combat.Engaged[other] == actor or crime:WantsArrest(other, actor)
            or (not follower and crime:ShouldAttack(actor, other, native.Stats(other), nil, knownWerewolf)) then
            return true
        end
    end

    return false
end

local function GetMode(player, bed)
    local actor = player.Actor

    if not actor or not actor.IsValid or not actor.Parent or actor:GetAttribute('Dead')
        or actor:GetAttribute('PlayerControlsDisabled') then
        return nil
    end

    if not actor:GetAttribute('RestEnabled') and (native.ReadGlobal(player, 'CharGenState') or 0) >= 0 then
        return nil
    end

    if bed and (not bed.IsValid or bed.Parent ~= actor.Parent or not native.CanInteract(actor, bed)) then
        return nil
    end

    local water = actor.Parent:GetAttribute('WaterLevel')
    local walkingOnWater = water and (actor:GetAttribute('WaterWalking') or 0) > 0
        and math.abs(actor.Position.Z - water) < 1

    if actor.IsUnderwater or walkingOnWater or (not bed and (not actor.IsGrounded or actor.IsFlying)) then
        return nil, 'sNotifyMessage1'
    end

    if EnemiesNearby(player, actor) then
        return nil, 'sNotifyMessage2'
    end

    if actor:GetAttribute('Werewolf') then
        if bed then
            return nil, 'sWerewolfRefusal'
        end

        return 'Werewolf'
    end

    local cell = records.Cells:Get(actor.Parent.Name)

    if not bed and cell and bit32.btest(cell.Flags, 4) then
        return 'Wait'
    end

    return 'Rest'
end

function Rest:Open(player, target)
    if not player or self.Session or self.PendingLevel or not native.IsPrivate or not native.AllowRest('Rest') then
        return
    end

    local bed = if target and target:IsA('Activator') then target else nil
    local mode, reason = GetMode(player, bed)

    if not mode then
        if reason then
            combat.Notifications:FireClient(player, '#{' .. reason .. '}')
        end

        return
    end

    local actor = player.Actor

    if bed and not crime:UseBed(actor, bed) then
        combat.Notifications:FireClient(player, '#{sNotifyMessage64}')
        return
    end

    combat:Initialize(actor)
    self.Revision += 1
    self.Session = {Player = player, Actor = actor, Bed = bed, Mode = mode, Completed = 0}

    local injured = actor:GetAttribute('Health') < actor:GetAttribute('MaxHealth')
        or actor:GetAttribute('Magicka') < actor:GetAttribute('MaxMagicka')

    self.Channel:FireClient(player, 'Open', self.Revision, mode, mode == 'Rest' and injured)
end

local function PlanEncounter(session)
    local cell = records.Cells:Get(session.Actor.Parent.Name)

    if not session.Sleeping or not cell or cell.IsInterior then
        return
    end

    local region = records.Regions:Get(cell.RegionId)
    local hours = session.Hours

    if region and region.SleepListId ~= '' and math.random(0, hours - 1) < (settings.fsleeprandmod or 0.1) * hours then
        local remaining = math.floor((settings.fsleeprestmod or 0.5) * hours)

        if remaining > 0 then
            session.InterruptAt = math.max(1, hours - remaining)
            session.CreatureList = region.SleepListId
        end
    end
end

function Rest:Request(player, action, revision, ...)
    if action == 'LevelUp' then
        local pending = self.PendingLevel

        if not pending or pending.Player ~= player or revision ~= self.Revision then
            return
        end

        local actor = pending.Actor
        local valid = actor == player.Actor and actor.IsValid and not actor:GetAttribute('Dead')
            and actor.Morrowind.Stats.Level == pending.Level and actor.Morrowind.Stats.CanLevelUp

        if valid and not combat.Progression:LevelUp(actor, {...}, combat.Magic) then
            self.Channel:FireClient(player, 'RetryLevel', revision)
            return
        end

        self.PendingLevel = nil
        self.Channel:FireClient(player, 'CloseLevel', revision)
        return
    end

    local hours = ...
    if action == 'Range' then
        if native.IsPrivate and type(hours) == 'number' and hours >= 3584 and hours <= 7168 then
            processingRange = hours
        end

        return
    end

    if action == 'Open' then
        self:Open(player)
        return
    end

    local session = self.Session

    if not session or session.Player ~= player or revision ~= self.Revision then
        return
    end

    if session.Hours then
        if action == 'Covered' and not session.Delay then
            session.Delay = 0.2
            native.SetAdvancingTime(true)
        end

        return
    end

    if action == 'Cancel' or session.Actor ~= player.Actor or GetMode(player, session.Bed) ~= session.Mode then
        self:Finish()
        return
    end

    if action == 'Heal' and session.Mode == 'Rest' then
        hours = math.clamp(recovery:UntilHealed(session.Actor), 1, 24 * 365)
    elseif action ~= 'Start' or type(hours) ~= 'number' or hours % 1 ~= 0 or hours < 1 or hours > 24 then
        self:Finish()
        return
    end

    local sleeping = session.Mode == 'Rest'
    session.Advance = native.BeginTimePassage(if sleeping then 'Rest' else 'Wait')

    if not session.Advance then
        self:Finish()
        return
    end

    session.Hours = hours
    session.Sleeping = sleeping

    -- Save the pre-skip world while the client fades out. No sleep scripts
    -- or clock changes run until the client has covered the scene.
    native.Services.PersistenceService:RequestAutosave()
    PlanEncounter(session)
    self.Channel:FireClient(player, 'Start', revision, hours)
end

function Rest:IsSleeping(player)
    local session = self.Session
    return session ~= nil and session.Player == player and session.Delay ~= nil and session.Sleeping == true and not session.Wake
end

function Rest:Wake(player)
    if self:IsSleeping(player) then
        self.Session.Wake = true
    end
end

function Rest:Finish()
    local session = self.Session
    self.Session = nil

    native.SetAdvancingTime(false)

    if session and session.Player.IsValid then
        local actor = session.Actor
        local rested = session.Sleeping and session.Completed > 0 and actor.IsValid and not actor:GetAttribute('Dead')
        local levelUp = rested and actor.Morrowind and actor.Morrowind.Stats.CanLevelUp

        local date = time:GetTime()
        local finish = date.DaysPassed * 24 + date.Hour

        if levelUp and actor == session.Player.Actor then
            local progress = native.Load(actor, 'Progress')
            local level = actor.Morrowind.Stats.Level
            self.PendingLevel = {Actor = actor, Player = session.Player, Level = level}
            self.Channel:FireClient(session.Player, 'Finish', self.Revision, true, finish, level + 1,
                progress.Specialization0 or 0, progress.Specialization1 or 0, progress.Specialization2 or 0)
        else
            self.Channel:FireClient(session.Player, 'Finish', self.Revision, false, finish)
        end
    end
end

function Rest:Step(delta)
    local session = self.Session

    if not session or not session.Delay then
        return
    end

    local actor = session.Actor

    if session.Wake or not actor.IsValid or actor:GetAttribute('Dead') or session.Completed >= session.Hours then
        self:Finish()
        return
    end

    session.Delay -= delta

    if session.Delay > 0 then
        return
    end

    -- Yield between hours so that sleep scripts can interrupt even a long recovery.
    session.Advance(1)
    session.Completed += 1
    self.Channel:FireClient(session.Player, 'Progress', self.Revision, session.Completed)

    if session.Completed == session.InterruptAt and not actor:GetAttribute('Dead') then
        local creature = native.RollCreature(session.CreatureList, actor:GetAttribute('Level') or 1, 1)

        if creature then
            local position = native.WanderPoint(actor, actor.Position, 256, math.random())
            native.ActorService:Spawn(actor.Parent, creature, position or actor.Position + Vector3.new(128, 0, 0))
        end

        combat.Notifications:FireClient(session.Player, '#{sSleepInterrupt}')
        self:Finish()
    end
end

return Rest.new()
