local Services = Numidium.Services
local AnimationService = Services.AnimationService
local BlendMask = AnimationService.BlendMask
local WeaponType = Numidium.Morrowind.Enum.WeaponType
local MagicVisuals = require('scripts.numidium-v2.morrowind.magic_visuals')
local ItemSounds = require('scripts.numidium-v2.morrowind.item_sounds')

-- Layer order follows the Morrowind skeleton. A drawn weapon takes precedence over
-- idle, but only its upper body should override movement and crouching.
local idlePriority = 0
local weaponLegsPriority = 1
local sneakLegsPriority = 2
local swimPriority = 3
local jumpPriority = 4
local motionPriority = 5
local gesturePriority = 6
local actionPriority = 7
local blockPriority = 8
local heldLightPriority = 10
local deathPriority = 12

local function IsWeaponOrTool(group)
    return group ~= '' and group ~= 'handtohand' and group ~= 'spellcast'
end

local function IsRanged(group)
    return group == 'bowandarrow' or group == 'crossbow'
end

local ActorController = {}
ActorController.__index = ActorController

function ActorController.new(animator, previous)
    if previous then
        previous:SetOffhand(nil, false)

        -- A camera switch changes the animation sources on the same animator.
        for _, track in {previous.Idle, previous.Motion, previous.IdleGesture, previous.Draw, previous.Action, previous.Death} do
            track:Stop()
        end
    end

    local self = setmetatable({}, ActorController)
    self.Animator = animator
    self.Actor = animator.Actor
    self.FirstPerson = animator.FirstPerson
    -- A corpse entering view is already at rest. Keep a live death's progress
    -- across rig changes, including switching the local player out of first person.
    self.DeathProgress = if previous and previous.Death then previous.Death.Progress
        elseif not animator.IsLocal and animator.Actor:GetAttribute('Dead') then 1 else 0
    self.LastCastStart = previous and previous.LastCastStart
    self.MagicVisuals = MagicVisuals.new(animator)
    self.Stance = previous and previous.Stance
    self.Equipment = if previous then previous.Equipment else ''
    self.RawGroup = if previous then previous.RawGroup else ''
    self.TurnTime = 0
    self.GroundHeight = animator.Position.Z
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

function ActorController:CreateWeaponTrack(name, startKey, stopKey)
    local track = self:CreateTrack(name, actionPriority, BlendMask.All, startKey, stopKey)

    if not track then
        return nil
    end

    local movingParts = if self.Animator.IsBipedal then BlendMask.LowerBody else BlendMask.All

    track:SetBlendPriority(movingParts, weaponLegsPriority)
    return track
end

function ActorController:GetWeaponGroup(group)
    if not IsWeaponOrTool(group) or self:HasGroup(group) then
        return group
    end

    return if self.TwoHandedMelee then 'weapontwohand' else 'weapononehand'
end

function ActorController:UpdateDraw()
    local drawing = self.Stance == 'Weapon'
    local track = self.Draw

    local throwing = self.RawGroup == 'throwweapon' and self.Action and self.Direction == 'shoot'
        and self.Phase == 'Strike' and self.Action.Progress >= self.ReleaseProgress
    if throwing and self.Action.Progress < self.ReloadProgress then
        self.ThrowReleased = true
        drawing = false
    elseif self.ThrowReleased then
        self.ThrowReleased = false

        if throwing and drawing then
            local weapon = self.Actor.Equipment:GetRecord('CarriedRight')
            local sound = weapon and ItemSounds.GetPickupSound(weapon)
            if sound then
                Services.SoundService:PlaySoundOn(sound, self.Actor)
            end
        end
    end

    if track and track.IsPlaying then
        if self.AttachTime and track.Progress * self.DrawLength < self.AttachTime then
            self.Animator.ShowEquipment = self.BeforeAttach
            return
        end
    else
        self.Draw = nil
    end

    self.Animator.ShowEquipment = drawing
end

function ActorController:PlayWeaponSound(stance, group)
    -- The first observation establishes the pose of an actor entering view.
    if not self.Stance or self.Stance == stance then
        return
    end

    local drawing = stance == 'Weapon' and IsWeaponOrTool(group)
    local sheathing = stance == 'Nothing' and IsWeaponOrTool(self.RawGroup)

    if not drawing and not sheathing then
        return
    end

    -- Animation fallbacks can share a pose, but the sound belongs to the item.
    local equipment = self.Actor.Equipment
    local record = equipment and equipment:GetRecord('CarriedRight')
    local sound = if drawing then ItemSounds.GetPickupSound(record) else ItemSounds.GetDropSound(record)

    if sound then
        Services.SoundService:PlaySoundOn(sound, self.Actor)
    end
end

function ActorController:UpdateEquipment()
    local animator = self.Animator
    local stance = animator.Stance

    local group = if stance == 'Nothing' then '' else animator.EquipmentGroup

    if self.Configured and stance == self.Stance and group == self.RawGroup then
        self:UpdateDraw()
        return
    end

    local previous = self.Equipment
    local changed = stance ~= (self.Stance or 'Nothing') or group ~= self.RawGroup
    local swapping = IsWeaponOrTool(self.RawGroup) and IsWeaponOrTool(group)

    self:PlayWeaponSound(stance, group)

    self.Configured = true
    self.Stance = stance
    self.RawGroup = group
    self.TwoHandedMelee = IsWeaponOrTool(group) and animator.EquipmentTwoHanded and not IsRanged(group)
    self.Equipment = self:GetWeaponGroup(group)
    self.Suffix = if group == '' or (not animator.IsBipedal and not IsWeaponOrTool(group)) then '' else animator.EquipmentSuffix

    if self.Draw then
        self.Draw:Stop()
        self.Draw = nil
    end

    local holstering = stance == 'Nothing'
    local name = if holstering then previous else self.Equipment

    animator:SetEquipmentAnimation(if self:HasGroup(name) then name else '', IsRanged(name))

    if changed and not swapping and (animator.IsBipedal or IsWeaponOrTool(name)) then
        local action = if holstering then 'unequip' else 'equip'
        local track = self:CreateWeaponTrack(name, action .. ' start', action .. ' stop')

        if track then
            self.BeforeAttach = holstering and animator.ShowEquipment
            self.AttachTime = track:GetKeyTime(if holstering then 'unequip detach' else 'equip attach')
            self.DrawLength = track.Length
            self.Draw = track
            track:Play()
        end
    end

    self:UpdateDraw()
end

function ActorController:UpdateOffhand()
    -- Other players expose their equipped records even when their inventory is private.
    local equipment = self.Actor.Equipment
    local offhand = equipment and equipment:GetRecord('CarriedLeft')
    local light = offhand and offhand:IsA('LightRecord')
    local visible = nil

    if offhand and self.Stance ~= 'Nothing' then
        visible = not self.Animator.EquipmentTwoHanded
    elseif light then
        visible = true
    end

    self:SetOffhand(visible, light)
end

function ActorController:SetOffhand(visible, light)
    if self.OffhandVisible ~= visible then
        self.Animator.ShowOffhand = visible
        self.OffhandVisible = visible
    end

    if not light or not visible then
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

-- Stock Morrowind has no 1s/1b/2b locomotion. Prefer an exact clip from a
-- mod, then the appropriate sword set, then keep the ready pose above the legs.
function ActorController:GetMotionGroup(base, turning)
    local suffix = self.Suffix

    if suffix == '' or (self.Animator.Swimming and base ~= 'idle') then
        return self:FindGroup(base), BlendMask.All
    end

    local exact = if turning and suffix == 'spell' then suffix .. base else base .. suffix

    if self:HasGroup(exact) then
        return exact, BlendMask.All
    end

    if IsWeaponOrTool(self.RawGroup) then
        local fallback = base .. (if self.TwoHandedMelee then '2c' else '1h')

        if self:HasGroup(fallback) then
            local mask = if self.RawGroup == 'crossbow' then BlendMask.LowerBody else BlendMask.All

            return fallback, mask
        end
    end

    return self:FindGroup(base), BlendMask.LowerBody
end

function ActorController:GetIdleGroup()
    if self.Animator.Swimming and self:HasGroup('idleswim') then
        return 'idleswim', swimPriority
    elseif self.Animator.Sneaking and not self.Animator.Swimming and self:HasGroup('idlesneak') then
        return 'idlesneak', idlePriority
    end

    local name = self:GetMotionGroup('idle')

    return name, idlePriority
end

function ActorController:UpdateReadyPose()
    local name, priority = self:GetIdleGroup()

    if self.Idle and self.Idle.Name == name and self.Idle.IsPlaying then
        return
    end

    if self.Idle then
        self.Idle:Stop()
        self.Idle = nil
    end

    if not name then
        return
    end

    local track = self.Animator:LoadAnimation(name)
    track.Priority = priority
    track.Looped = true

    if name == 'idlesneak' then
        track:SetBlendPriority(BlendMask.LowerBody, sneakLegsPriority)
    elseif name ~= 'idle' and name ~= 'idleswim' then
        -- Let the clip reach its ending occasionally, including the first-person sword flourish.
        track.LoopCount = math.random(1, 4)
    end

    track:Play()
    self.Idle = track
end

function ActorController:GetMotion(delta)
    local animator = self.Animator

    -- Losing a contact without leaving the foot clearance is not a jump. Measure
    -- travel instead of counting rendered frames, and keep the clip through its apex.
    local height = animator.Position.Z
    if animator.Grounded or animator.Swimming or self.Actor:GetAttribute('Flying') then
        self.GroundHeight = height
    elseif self.State == 'Air' or math.abs(height - self.GroundHeight) > 1 then
        local name, mask = self:GetMotionGroup('jump')

        return name, 'Air', mask
    end

    -- The speaker has stopped. As they face the listener, smoothed walking
    -- velocity can briefly look like a sidestep and delay the greeting gesture.
    if self.Actor:GetAttribute('Greeting') then
        self.TurnTime = 0
        return nil, 'Idle'
    end

    if animator.Speed > 3 and (animator.Forward ~= 0 or animator.Right ~= 0) then
        local direction = self:GetDirection()
        local gait = if animator.Running then 'run' else 'walk'

        if animator.Swimming then
            gait = 'swim' .. gait
        elseif animator.Sneaking then
            gait = 'sneak'
        end

        local name, mask = self:GetMotionGroup(gait .. direction)

        if not name then
            name, mask = self:GetMotionGroup('walk' .. direction)
        end

        if not name then
            name, mask = self:GetMotionGroup('walkforward')
        end

        return name, 'Moving', mask
    end

    -- Standing turns move the feet. Keep the first-person arms in their ready pose.
    if self.FirstPerson then
        return nil, 'Idle'
    end

    if math.abs(animator.TurnSpeed) > 0.45 then
        self.TurnTime = 0.12
        self.TurnGroup = if animator.TurnSpeed > 0 then 'turnright' else 'turnleft'
    else
        self.TurnTime -= delta
    end

    if self.TurnTime > 0 and not animator.Sneaking then
        local base = if animator.Swimming then 'swim' .. self.TurnGroup else self.TurnGroup
        local name, mask = self:GetMotionGroup(base, true)

        return name, 'Turn', mask
    end

    return nil, 'Idle'
end

function ActorController:UpdateMotion(delta)
    self:UpdateReadyPose()

    local name, state, mask = self:GetMotion(delta)
    local previous = self.Motion
    local progress = 0

    if previous and (previous.Name ~= name or previous.BlendMask ~= mask or not previous.IsPlaying) then
        if self.State == 'Moving' and state == 'Moving' then
            progress = previous.Progress
        end

        previous:Stop()
        self.Motion = nil

        if self.State == 'Air' and state ~= 'Air' and not self.Animator.Swimming then
            local landing = self:CreateTrack(previous.Name, jumpPriority, previous.BlendMask, 'loop stop')

            if landing then
                landing:Play()
            end
        end
    end

    if name and not self.Motion then
        local track = self.Animator:LoadAnimation(name)
        track.Priority = if state == 'Air' then jumpPriority else motionPriority
        track.BlendMask = mask
        track.Looped = true
        track:Play(progress)

        self.Motion = track
        self.Velocity = track.Velocity
    end

    self.State = state

    if self.Motion and state == 'Moving' and self.Velocity > 1 then
        local strideScale = self.Actor:GetAttribute('StrideScale') or 1
        local limit = if self.Actor:IsA('Creature') then 10 else 4

        self.Motion.Speed = math.clamp(self.Animator.Speed / (self.Velocity * strideScale), 0.15, limit)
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
    local gesture

    if self.Actor:GetAttribute('Greeting') then
        -- Repeat idle2 during a greeting and let the last gesture finish naturally.
        self.IdleTime = 0
        if self.IdleGesture and self.IdleGesture.Name == 'idle2' and self.IdleGesture.IsPlaying then
            return
        end

        gesture = 'idle2'
    elseif self.IdleTime >= 20 and Services.SoundService.IsVoiceDone(self.Actor) then
        gesture = 'idle' .. math.random(2, 9)
    else
        return
    end

    if self.IdleGesture then
        self.IdleGesture:Stop()
    end

    self.IdleTime = 0
    self.IdleGesture = self:CreateTrack(gesture, gesturePriority, BlendMask.All)

    if self.IdleGesture then
        self.IdleGesture:Play()
    end
end

function ActorController:CreateAction(name)
    if name == 'knockdown' then
        return self:CreateTrack(name, deathPriority - 1, BlendMask.All)
    end

    if name == 'shield' then
        if self.HeldLight then
            return nil
        end

        local track = self:CreateTrack(name, blockPriority, BlendMask.All, 'block start', 'block stop')

        if track then
            track:SetBlendPriority(BlendMask.All, gesturePriority)
            track:SetBlendPriority(BlendMask.LowerBody, weaponLegsPriority)
            track:SetBlendPriority(BlendMask.LeftArm, blockPriority)
        end

        return track
    end

    if name ~= 'spellcast' and self.Actor:GetAttribute('CastSpell') then
        return self:CreateWeaponTrack(name)
    end

    if name == 'attack1' and not self:HasGroup(name) then
        local group = self.Equipment

        return self:CreateWeaponTrack(group, 'chop start', 'chop large follow stop')
            or self:CreateWeaponTrack(group, 'shoot start', 'shoot follow stop')
    end

    if name == 'spellcast' then
        local range = self.Actor:GetAttribute('CastRange')

        if range then
            return self:CreateWeaponTrack(name, range .. ' start', range .. ' stop')
        end

        return self:CreateWeaponTrack(name, 'target start', 'target stop')
            or self:CreateWeaponTrack(name, 'self start', 'self stop')
    end

    return self:CreateTrack(name, actionPriority, BlendMask.All)
end

function ActorController:GetAttackTrack(group, kind, phase, strength)
    if kind == 'natural' then
        -- Like weapon swings, natural clips leave the legs to locomotion on
        -- bipeds and yield the whole skeleton to movement on other creatures.
        return self:CreateWeaponTrack(group), 0
    end

    local prefix = kind .. ' '

    if phase == 'Windup' then
        return self:CreateWeaponTrack(group, prefix .. 'start', prefix .. 'max attack'), 0
    elseif phase == 'Recovery' then
        local size = if strength < 0.33 then 'small' elseif strength < 0.66 then 'medium' else 'large'
        local follow = prefix .. size .. ' follow '

        return self:CreateWeaponTrack(group, follow .. 'start', follow .. 'stop'), 0
    end

    local start = prefix .. 'max attack'
    local stop = if kind == 'shoot' then 'shoot follow stop' else prefix .. 'hit'
    local track = self:CreateWeaponTrack(group, start, stop)
    local skip = self:CreateWeaponTrack(group, start, prefix .. 'min hit')

    return track, if skip then skip.Length * (1 - strength) else 0
end

-- Predict only the local pose. Damage, costs, sounds and remote poses always follow SERVER.
function ActorController:PredictAttack()
    local sequence, input, direction = Numidium.MorrowindServices.CombatService:GetPendingAttack()

    if not sequence or sequence <= (self.Actor:GetAttribute('LastCombatRequest') or 0)
        or self.Animator.Stance ~= 'Weapon' or self.Actor:GetAttribute('Stagger') then
        return nil
    end

    local group = self.Equipment

    if input == 'Begin' then
        if IsRanged(group) or group == 'throwweapon' then
            direction = 'shoot'
        elseif direction ~= 'slash' and direction ~= 'thrust' then
            direction = 'chop'
        end

        return 'Windup', group, direction
    elseif input == 'Release' and self.Phase == 'Windup' and self.Action then
        local prefix = self.Direction .. ' '
        local lead = self:CreateWeaponTrack(self.ActionName, prefix .. 'start', prefix .. 'min attack')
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
    local length = track.Length

    if self.Direction == 'shoot' then
        -- Track-relative progress also works when prediction or replication skips past a key.
        if phase == 'Windup' then
            self.AttachProgress = (track:GetKeyTime('shoot attach') or 0) / length
            self.AimProgress = (track:GetKeyTime('shoot min attack') or 0) / length
        else
            self.ShotSequence = self.ReleaseSequence or self.Actor:GetAttribute('LastCombatRequest')
            self.SentDraw = false
            self.SentRelease = false
            self.ReleaseProgress = (track:GetKeyTime('shoot release') or 0) / length
            self.FollowProgress = (track:GetKeyTime('shoot follow start') or 0) / length
            self.ReloadProgress = (track:GetKeyTime('shoot follow attach') or length) / length
        end
    end

    track:Play(math.min(1, (skip + elapsed * track.Speed) / length))

    self.Action = track
    self.SwingStrength = strength
end

function ActorController:ShowAmmunition()
    if not IsRanged(self.RawGroup) or not self.Animator.ShowEquipment then
        return false
    end

    local crossbow = self.RawGroup == 'crossbow'
    local loaded = crossbow

    if self.Action and self.Direction == 'shoot' and self.ActionName == self.Equipment then
        local progress = self.Action.Progress

        if self.Phase == 'Windup' then
            loaded = crossbow or progress >= self.AttachProgress
        elseif self.Phase == 'Strike' then
            loaded = progress < self.ReleaseProgress or (crossbow and progress >= self.ReloadProgress)
        end
    end

    local equipment = self.Actor.Equipment
    local ammo = loaded and equipment and equipment:GetRecord('Ammunition')
    local expected = if crossbow then WeaponType.Bolt else WeaponType.Arrow

    return (ammo and ammo.Type == expected) or false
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

    if phase and name and direction ~= 'natural' then
        name = self:GetWeaponGroup(name)
    end

    if phase == 'Hold' then
        phase = 'Windup'
    end

    -- Two consecutive natural attacks can use the same group, even across a single network tick.
    local newClip = direction == 'natural' and startTime ~= self.ActionStart

    if not newClip and self:ContinueSwing(phase, name, direction, strength) then
        return
    end

    self.ReleaseSequence = nil

    if self.Animator.IsLocal and Numidium.MorrowindServices.CombatService and phase ~= 'Strike' and phase ~= 'Recovery' then
        local prediction, group, kind, charge, sequence = self:PredictAttack()

        if prediction then
            phase, name, direction = prediction, group, kind
            strength = charge or 0
            startTime = self.Animator.SimulationTime
            self.ReleaseSequence = sequence
        end
    end

    if self.ActionName == name and self.Phase == phase and self.Direction == direction
        and (self.ActionStart == startTime or (not newClip and phase and self.Action and self.Action.IsPlaying)) then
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

    if self.Actor:GetAttribute('CastSpell') and self.LastCastStart ~= startTime then
        self.LastCastStart = startTime
        self.MagicVisuals:PlayCast()
    end

    local track = self:CreateAction(name)

    if track then
        local duration = finish - startTime

        track.Speed = math.min(100, track.Length / duration)
        track:Play(math.clamp(elapsed / duration, 0, 1))
        self.Action = track
    end
end

function ActorController:UpdateAimPose()
    local aiming = self.Direction == 'shoot' and self.Action ~= nil and self.Phase ~= nil
    local weight = 0
    if aiming then
        local progress = self.Action.Progress
        weight = 1
        if self.Phase == 'Windup' and self.AimProgress > 0 then
            weight = math.clamp(progress / self.AimProgress, 0, 1)
        elseif self.Phase == 'Strike' then
            local start = self.FollowProgress
            local follow = (progress - start) / math.max(0.001, 1 - start)
            weight = 1 - math.clamp(follow * (if self.RawGroup == 'crossbow' then 10 else 1), 0, 1)
        end
    end
    if weight ~= self.PitchWeight or aiming ~= self.Aiming then
        self.Animator:SetAimPose(weight, aiming)
        self.PitchWeight, self.Aiming = weight, aiming
    end
end

function ActorController:ReportAttachment()
    if not self.Animator.IsLocal or not self.ReleaseEvent or not self.ShotSequence or self.SentRelease
        or self.Phase ~= 'Strike' or self.Direction ~= 'shoot' or not self.Action then
        return
    end

    -- Send the nocked pose ahead of the key as well. The server never waits for a
    -- render frame or a network round trip before processing its own release key.
    local released = self.Action.Progress >= self.ReleaseProgress
    if self.SentDraw and not released then
        return
    end
    local point = if self.RawGroup == 'throwweapon' then self.Animator.WeaponPosition else self.Animator.AmmunitionPosition
    if point then
        local offset = point - self.Animator.Position
        self.ReleaseEvent:FireServer(self.ShotSequence, offset.X, offset.Y, offset.Z, self.FirstPerson, released)
        self.SentDraw = true
        self.SentRelease = released
    end
end

function ActorController:Update(delta)
    if self.Actor:GetAttribute('Dead') then
        if self.Aiming then
            self.Animator:SetAimPose(0, false)
            self.PitchWeight, self.Aiming = 0, false
        end
        self.Animator.ShowAmmunition = false
        self:SetOffhand(nil, false)

        if not self.Death then
            local name = self:FindGroup(self.Animator.Swimming and 'swimdeath', 'death1', 'death2', 'death')

            if name then
                self.Death = self.Animator:LoadAnimation(name)
                self.Death.Priority = deathPriority
                self.Death.HoldLastFrame = true
                self.Death:Play(self.DeathProgress)
            end
        end

        -- First-person arms have no full-body death. Wait for the camera to change rigs.
        local finished = not self.FirstPerson and (not self.Death or self.Death.Progress >= 0.999 or not self.Death.IsPlaying)

        self.MagicVisuals:UpdateLoops(finished)
        return finished
    end

    self.DeathProgress = 0

    if self.Death then
        self.Death:Stop()
        self.Death = nil
    end

    self.MagicVisuals:UpdateLoops(false)
    -- Sample before UpdateDraw can hide a thrown weapon or a completed clip is retired.
    self:ReportAttachment()
    self:UpdateEquipment()
    self:UpdateOffhand()
    self:UpdateMotion(delta)
    self:UpdateAction()
    self:UpdateAimPose()
    self:ReportAttachment()
    self.Animator.ShowAmmunition = self:ShowAmmunition()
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
            controller.ReleaseEvent = self.ReleaseEvent
            self.Controllers[animator] = controller
        end

        local finished = controller:Update(delta)

        if finished and Services.RunService.FinishPlayerDeath and not self.DeathReported
            and controller.Actor == Services.PlayerService.LocalPlayer.Actor then
            self.DeathReported = true
            Services.RunService:FinishPlayerDeath()
        end
    end
end

function AnimationController.OnVoice(actor, path, ...)
    local animator = actor.Animator

    if not animator then
        return
    end

    -- Incidental dialogue should never cut off a line already being spoken.
    local dialogue = select('#', ...) > 0

    if dialogue and (not Services.SoundService.IsVoiceDone(actor) or actor:GetAttribute('KnockedDown')
        or (actor:IsA('NPC') and animator.Swimming)) then
        return
    end

    if path ~= '' then
        Services.SoundService.PlayVoice(path, actor)
    end

    if dialogue and Services.SettingsService.Interface.Subtitles then
        local subtitle = table.concat({...})

        if subtitle ~= '' then
            local MessageStack = require('scripts.numidium-v2.morrowind.ui.message_stack')

            MessageStack.Get():ShowSubtitle(subtitle)
        end
    end
end

function AnimationController:Mount()
    self.ReleaseEvent = Services.ReplicationService:GetEvent('Numidium.ReleaseAttachment')
    local voiceEvent = Services.ReplicationService:GetEvent('Numidium.Voice')
    local magicHit = Services.ReplicationService:GetEvent('Numidium.MagicHit')

    voiceEvent.OnClientEvent:Connect(AnimationController.OnVoice)
    magicHit.OnClientEvent:Connect(MagicVisuals.OnHit)

    Services.RunService.PreRender:Connect(function(delta)
        if not Services.UIService:IsPaused() then
            self:Update(delta)
        end
    end)
end

return AnimationController
