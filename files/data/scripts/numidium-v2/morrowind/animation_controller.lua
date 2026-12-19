local Services = Numidium.Services
local AnimationService = Services.AnimationService
local BlendMask = AnimationService.BlendMask

local motionPriority = 2
local gesturePriority = 3
local actionPriority = 5
local heldLightPriority = 6
local deathPriority = 8

local ActorController = {}
ActorController.__index = ActorController

function ActorController.new(animator, previous)
    if previous then
        previous:SetHeldLightVisible(nil)
    end

    local self = setmetatable({}, ActorController)
    self.Animator = animator
    self.Actor = animator.Actor
    self.FirstPerson = animator.FirstPerson
    self.Stance = if previous then previous.Stance else 'Nothing'
    self.Equipment = if previous then previous.Equipment else ''
    self.TurnTime = 0
    self.AirTime = 0
    self.IdleTime = 0
    self.Available = {}

    return self
end

function ActorController:HasGroup(name)
    if self.Available[name] == nil then
        self.Available[name] = name ~= '' and self.Animator:HasAnimation(name)
    end

    return self.Available[name]
end

function ActorController:FindGroup(...)
    for index = 1, select('#', ...) do
        local name = select(index, ...)

        if name and self:HasGroup(name) then
            return name
        end
    end

    return nil
end

function ActorController:CreateTrack(name, priority, mask, startKey, stopKey)
    if not self:HasGroup(name) then
        return nil
    end

    local track = self.Animator:LoadAnimation(name)
    track.Priority = priority
    track.BlendMask = mask
    track.StartKey = startKey or 'start'
    track.StopKey = stopKey or 'stop'

    if track.Length <= 0 then
        return nil
    end

    return track
end

function ActorController:UpdateEquipment()
    local stance = self.Animator.Stance

    if stance == 'Nothing' and self.Actor:GetAttribute('InCombat') and self.Actor.ClassName == 'NPC' then
        stance = 'Weapon'
    end

    local group = if stance == 'Nothing' then '' else self.Animator.EquipmentGroup
    self.Animator.ShowEquipment = stance == 'Weapon'

    if stance == self.Stance and group == self.Equipment then
        return
    end

    local action = if stance == 'Nothing' then 'unequip' else 'equip'
    local name = if stance == 'Nothing' then self.Equipment else group
    local track = self:CreateTrack(name, gesturePriority, BlendMask.UpperBody, action .. ' start', action .. ' stop')

    self.Stance = stance
    self.Equipment = group

    if track then
        track:Play()
    end
end

function ActorController:UpdateHeldLight()
    -- Other players expose their equipped records even when their inventory is private.
    local equipment = self.Actor.Equipment
    local offhand = equipment and equipment:GetRecord('CarriedLeft')

    if offhand and offhand:IsA('LightRecord') then
        self:SetHeldLightVisible(self.Stance == 'Nothing' or not self.Animator.EquipmentTwoHanded)
    else
        self:SetHeldLightVisible(nil)
    end
end

function ActorController:SetHeldLightVisible(visible)
    if self.HeldLightVisible ~= visible then
        self.Animator.ShowOffhand = visible
        self.HeldLightVisible = visible
    end

    if not visible then
        if self.HeldLight then
            self.HeldLight:Stop()
            self.HeldLight = nil
        end

        return
    end

    if self.HeldLight and self.HeldLight.IsPlaying then
        return
    end

    if self.Action and self.Action.Name == 'shield' then
        self.Action:Stop()
        self.Action = nil
    end

    local track = self:CreateTrack('torch', heldLightPriority, BlendMask.LeftArm)

    if track then
        track.Looped = true
        track:Play()
        self.HeldLight = track
    end
end

function ActorController:GetDirection()
    local right = self.Animator.Right
    local forward = self.Animator.Forward

    if math.abs(right) > math.abs(forward) then
        return if right < 0 then 'left' else 'right'
    end

    return if forward < 0 then 'back' else 'forward'
end

function ActorController:GetMotion(delta)
    local animator = self.Animator
    local suffix = if self.Stance == 'Nothing' then '' else animator.EquipmentSuffix

    -- A newly streamed actor may arrive one physics step before the floor contact.
    if animator.Grounded or animator.Swimming or self.Actor:GetAttribute('Flying') then
        self.AirTime = 0
    else
        self.AirTime += delta
    end

    if self.AirTime > 0.045 then
        return self:FindGroup('jump' .. suffix, 'jump', 'idle'), 'Air'
    end

    if animator.Speed > 3 and (animator.Forward ~= 0 or animator.Right ~= 0) then
        local direction = self:GetDirection()
        local gait = if animator.Running then 'run' else 'walk'

        if animator.Swimming then
            gait = 'swim' .. gait
        elseif animator.Sneaking then
            gait = 'sneak'
        end

        local name = gait .. direction
        local walk = 'walk' .. direction

        return self:FindGroup(name .. suffix, name, walk .. suffix, walk, 'walkforward', 'idle'), 'Moving'
    end

    if math.abs(animator.TurnSpeed) > 0.45 then
        self.TurnTime = 0
    self.AirTime = 0.12
        self.TurnGroup = if animator.TurnSpeed > 0 then 'turnright' else 'turnleft'
    else
        self.TurnTime -= delta
    end

    if self.TurnTime > 0 and not animator.Sneaking then
        local turn = self.TurnGroup
        local name = if animator.Swimming then 'swim' .. turn else turn

        return self:FindGroup(name .. suffix, name, turn, 'idle' .. suffix, 'idle'), 'Turn'
    end

    local idle = if animator.Swimming then 'idleswim' elseif animator.Sneaking then 'idlesneak' else 'idle'

    return self:FindGroup(idle .. suffix, idle, 'idle' .. suffix, 'idle'), 'Idle'
end

function ActorController:UpdateMotion(delta)
    local name, state = self:GetMotion(delta)
    local previous = self.Motion

    if self.State == 'Air' and state ~= 'Air' and previous and not self.Animator.Swimming then
        local landing = self:CreateTrack(previous.Name, gesturePriority, BlendMask.LowerBody, 'loop stop')

        if landing then
            landing:Play()
        end
    end

    if not name and previous then
        previous:Stop()
        self.Motion = nil
    end

    if name and (not previous or previous.Name ~= name or not previous.IsPlaying) then
        local progress = if previous and self.State == 'Moving' and state == 'Moving' then previous.Progress else 0
        local track = self.Animator:LoadAnimation(name)
        track.Priority = motionPriority
        track.Looped = true
        track:Play(progress)

        self.Motion = track
        self.Velocity = track.Velocity
    end

    self.State = state

    if self.Motion and state == 'Moving' and self.Velocity > 1 then
        local strideScale = self.Actor:GetAttribute('StrideScale') or 1

        self.Motion.Speed = math.clamp(self.Animator.Speed / (self.Velocity * strideScale), 0.15, 4)
    end

    self:UpdateIdle(delta)
end

function ActorController:UpdateIdle(delta)
    if self.State ~= 'Idle' or self.Animator.FirstPerson or self.Stance ~= 'Nothing'
        or self.Animator.Swimming or self.Animator.Sneaking or self.Actor:GetAttribute('Animation')
        or self.Actor:GetAttribute('ConversationTarget') then
        self.IdleTime = 0

        if self.IdleGesture then
            self.IdleGesture:Stop()
            self.IdleGesture = nil
        end

        return
    end

    self.IdleTime += delta

    if self.IdleTime >= 20 and Services.SoundService.IsVoiceDone(self.Actor) then
        self.IdleTime = 0
        self.IdleGesture = self:CreateTrack('idle' .. math.random(2, 9), gesturePriority, BlendMask.All)

        if self.IdleGesture then
            self.IdleGesture:Play()
        end
    end
end

function ActorController:CreateAction(name)
    if name == 'shield' then
        if self.HeldLight then
            return nil
        end

        return self:CreateTrack(name, actionPriority, BlendMask.UpperBody, 'block start', 'block stop')
    end

    if name == 'attack1' and not self:HasGroup(name) then
        local group = self.Animator.EquipmentGroup

        return self:CreateTrack(group, actionPriority, BlendMask.UpperBody, 'chop start', 'chop large follow stop')
            or self:CreateTrack(group, actionPriority, BlendMask.UpperBody, 'shoot start', 'shoot follow stop')
    end

    if name == 'spellcast' then
        return self:CreateTrack(name, actionPriority, BlendMask.UpperBody, 'target start', 'target stop')
            or self:CreateTrack(name, actionPriority, BlendMask.UpperBody, 'self start', 'self stop')
    end

    return self:CreateTrack(name, actionPriority, BlendMask.All)
end

function ActorController:GetAttackTrack(group, kind, phase, strength)
    if kind == 'natural' then
        return self:CreateTrack(group, actionPriority, BlendMask.All), 0
    end

    local prefix = kind .. ' '
    local mask = BlendMask.UpperBody

    if phase == 'Windup' then
        return self:CreateTrack(group, actionPriority, mask, prefix .. 'start', prefix .. 'max attack'), 0
    elseif phase == 'Recovery' then
        local size = if strength < 0.33 then 'small' elseif strength < 0.66 then 'medium' else 'large'
        local follow = prefix .. size .. ' follow '

        return self:CreateTrack(group, actionPriority, mask, follow .. 'start', follow .. 'stop'), 0
    end

    local start = prefix .. 'max attack'
    local stop = if kind == 'shoot' then 'shoot follow stop' else prefix .. 'hit'
    local track = self:CreateTrack(group, actionPriority, mask, start, stop)
    local skip = self:CreateTrack(group, actionPriority, mask, start, prefix .. 'min hit')

    return track, if skip then skip.Length * (1 - strength) else 0
end

-- Predict only the local pose. Damage, costs, sounds and remote poses always follow SERVER.
function ActorController:PredictAttack()
    local sequence, input, direction = Services.CombatService:GetPendingAttack()

    if not sequence or sequence <= (self.Actor:GetAttribute('LastCombatRequest') or 0)
        or self.Animator.Stance ~= 'Weapon' or self.Actor:GetAttribute('Stagger') then
        return nil
    end

    local group = self.Animator.EquipmentGroup

    if not self:HasGroup(group) then
        group = if group == 'blunttwohand' then 'weapontwohand' else 'weapononehand'
    end

    if input == 'Begin' then
        if group == 'bowandarrow' or group == 'crossbow' or group == 'throwweapon' then
            direction = 'shoot'
        elseif direction ~= 'slash' and direction ~= 'thrust' then
            direction = 'chop'
        end

        return 'Windup', group, direction
    elseif input == 'Release' and self.Phase == 'Windup' and self.Action then
        local prefix = self.Direction .. ' '
        local lead = self:CreateTrack(self.ActionName, actionPriority, BlendMask.UpperBody,
            prefix .. 'start', prefix .. 'min attack')
        local minimum = if lead then lead.Length else 0
        local elapsed = self.Action.Progress * self.Action.Length

        if elapsed < minimum then
            return 'Windup', self.ActionName, self.Direction
        end

        local strength = math.clamp((elapsed - minimum) / math.max(0.001, self.Action.Length - minimum), 0, 1)

        return 'Strike', self.ActionName, self.Direction, strength, sequence
    elseif input == 'Cancel' then
        return 'Cancel'
    end

    return nil
end

function ActorController:PlayAttackSection(phase, strength, elapsed)
    local track, skip = self:GetAttackTrack(self.ActionName, self.Direction, phase, strength)

    -- If a model lacks follow-through keys, leave the hit pose in place until the swing ends.
    self.Phase = phase

    if not track then
        return
    end

    track.HoldLastFrame = true
    track.Speed = self.Actor:GetAttribute('AttackSpeed') or 1
    track:Play(math.min(1, (skip + elapsed * track.Speed) / track.Length))

    self.Action = track
    self.SwingStrength = strength
end

function ActorController:ContinueSwing(phase, name, direction, strength)
    if (self.Phase ~= 'Strike' and self.Phase ~= 'Recovery') or not self.Action or not self.Action.IsPlaying then
        return false
    end

    if phase == 'Strike' or phase == 'Recovery' then
        if name ~= self.ActionName or direction ~= self.Direction then
            return false
        end

        self.ReleaseSequence = nil
        self.SwingStrength = strength
    elseif self.ReleaseSequence then
        -- The release can be acknowledged while the server still reports the wind-up.
        local acknowledged = self.Actor:GetAttribute('LastCombatRequest') or 0

        if acknowledged == self.ReleaseSequence and not self.Actor:GetAttribute('CombatAccepted') then
            return false
        end

        if phase ~= 'Windup' and (name or acknowledged >= self.ReleaseSequence) then
            return false
        end
    else
        return false
    end

    -- Ranged and creature clips already include follow-through. Melee uses a separate
    -- section selected by strength. Switch at the local hit key, independent of server ticks.
    -- Progress is a float and can land just short of 1 on the hit frame.
    if self.Phase == 'Strike' and self.Direction ~= 'shoot' and self.Direction ~= 'natural'
        and self.Action.Progress >= 0.999 then
        self:PlayAttackSection('Recovery', self.SwingStrength, 0)
    end

    return true
end

function ActorController:UpdateAction()
    local name = self.Actor:GetAttribute('Animation')
    local startTime = self.Actor:GetAttribute('AnimationStart')
    local phase = self.Actor:GetAttribute('AttackPhase')
    local direction = self.Actor:GetAttribute('AttackType')
    local strength = self.Actor:GetAttribute('AttackStrength') or 0

    if phase == 'Hold' then
        phase = 'Windup'
    end

    if self:ContinueSwing(phase, name, direction, strength) then
        return
    end

    self.ReleaseSequence = nil

    if self.Animator.IsLocal and Services.CombatService and phase ~= 'Strike' and phase ~= 'Recovery' then
        local prediction, group, kind, charge, sequence = self:PredictAttack()

        if prediction then
            phase, name, direction = prediction, group, kind
            strength = charge or 0
            startTime = self.Animator.SimulationTime
            self.ReleaseSequence = sequence
        end
    end

    if self.ActionName == name and self.Phase == phase and self.Direction == direction
        and (self.ActionStart == startTime or (phase and self.Action and self.Action.IsPlaying)) then
        return
    end

    self.ActionName = name
    self.ActionStart = startTime
    self.Phase = phase
    self.Direction = direction

    if self.Action then
        self.Action:Stop()
        self.Action = nil
    end

    if not name or not startTime then
        return
    end

    local elapsed = math.max(0, self.Animator.SimulationTime - startTime)

    if phase then
        self:PlayAttackSection(phase, strength, elapsed)
        return
    end

    local finish = self.Actor:GetAttribute('AnimationEnd')

    if not finish or self.Animator.SimulationTime >= finish then
        return
    end

    local track = self:CreateAction(name)

    if track then
        local duration = finish - startTime

        track.Speed = math.min(100, track.Length / duration)
        track:Play(math.clamp(elapsed / duration, 0, 1))
        self.Action = track
    end
end

function ActorController:Update(delta)
    if self.Actor:GetAttribute('Dead') then
        self:SetHeldLightVisible(nil)

        if not self.Death then
            local name = self:FindGroup(self.Animator.Swimming and 'swimdeath', 'death1', 'death2', 'death')

            if name then
                self.Death = self.Animator:LoadAnimation(name)
                self.Death.Priority = deathPriority
                self.Death.HoldLastFrame = true
                self.Death:Play()
            end
        end

        return
    elseif self.Death then
        self.Death:Stop()
        self.Death = nil
    end

    self:UpdateEquipment()
    self:UpdateHeldLight()
    self:UpdateMotion(delta)
    self:UpdateAction()
end

local AnimationController = {}
AnimationController.__index = AnimationController

function AnimationController.new()
    local self = setmetatable({}, AnimationController)
    self.Controllers = {}

    return self
end

function AnimationController:Update(delta)
    for animator in self.Controllers do
        if not animator.IsValid then
            self.Controllers[animator] = nil
        end
    end

    for _, animator in AnimationService:GetAnimators() do
        local controller = self.Controllers[animator]

        if not controller or controller.FirstPerson ~= animator.FirstPerson then
            controller = ActorController.new(animator, controller)
            self.Controllers[animator] = controller
        end

        controller:Update(delta)
    end
end

function AnimationController:Mount()
    local voiceEvent = Services.ReplicationService:GetEvent('Numidium.Voice')

    voiceEvent.OnClientEvent:Connect(function(actor, path)
        if actor.Animator then
            Services.SoundService.PlayVoice(path, actor)
        end
    end)

    Services.RunService.PreRender:Connect(function(delta)
        if not Services.UIService:IsPaused() then
            self:Update(delta)
        end
    end)
end

return AnimationController
