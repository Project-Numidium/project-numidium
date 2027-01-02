local Animation = {}
local groups = {[0] = 'onehand', 'twohand', 'onehand', 'twohand', 'staff', 'bow'}
local directions = {'forward', 'backward', 'left', 'right'}

local function Poses(directory)
    local poses = {}
    for _, group in {'handtohand', 'onehand', 'twohand', 'staff', 'bow'} do
        for _, suffix in {'idle', 'blockidle', 'equip', 'unequip', 'attackleft', 'attackright', 'attackpower'} do
            local name = group .. suffix
            poses[name] = directory .. name .. '.kf'
        end
    end
    return poses
end

local function Motions(directory, creature, view)
    local motions = {}
    local function Add(name, file)
        motions[name] = directory .. file .. '.kf'
    end

    for action, suffix in {Jump = 'jumpstart', Fall = 'jumploop', Land = 'jumpland'} do
        -- Creatures can retain their full-body landing while moving.
        Add(if creature and action == 'Land' then 'Land:creature' else action, suffix)
        if not creature then
            for _, group in {'handtohand', 'onehand', 'twohand', 'staff', 'bow'} do
                Add(action .. ':' .. group, group .. suffix)
            end
        end
    end
    if view then
        return motions
    end

    Add('Death', 'death')
    Add('DeathIdle', 'idleanims/deathidle')
    Add('Idle', 'idle')
    Add('SneakIdle', 'sneakidle')
    Add('SwimIdle', 'swimidle')
    Add('TurnLeft', if creature then 'turnleft' else 'walkturnleft')
    Add('TurnRight', if creature then 'turnright' else 'walkturnright')
    if creature then
        Add('CombatTurnLeft', 'handtohandturnleft')
        Add('CombatTurnRight', 'handtohandturnright')
    end
    for _, direction in directions do
        if creature then
            Add('CombatWalk' .. direction, 'handtohand' .. direction)
            Add('CombatRun' .. direction, 'handtohandfast' .. direction)
        end
        Add('Walk' .. direction, (if creature then '' else 'walk') .. direction)
        Add('Run' .. direction, (if creature then 'fast' else 'walkfast') .. direction)
        Add('Sprint' .. direction, 'run' .. direction)
        Add('Sneak' .. direction, 'sneak' .. direction)
        Add('Swim' .. direction, 'swim' .. direction)
        Add('SwimFast' .. direction, 'swimfast' .. direction)
    end
    return motions
end

local body = 'characters/_male/'
Animation.Skeleton = body .. 'skeleton.nif'
Animation.UpperBody = 'Bip01 Spine'
Animation.Poses = Poses(body)
Animation.ViewSkeleton = 'characters/_1stperson/skeleton.nif'
Animation.ViewPoses = Poses('characters/_1stperson/')
Animation.ViewMotions = Motions('characters/_1stperson/', false, true)
Animation.Motions = Motions(body, false)

local rigs = {}
function Animation.Rig(skeleton, directory, creature)
    if not rigs[skeleton] then
        rigs[skeleton] = {
            Skeleton = skeleton,
            UpperBody = Animation.UpperBody,
            MotionRoot = 'Bip01',
            Motions = if creature then Motions(directory, true) else Animation.Motions,
            Poses = if creature then Poses(directory) else Animation.Poses,
        }
    end
    return rigs[skeleton]
end

local function AttackClips(group, sequence)
    local prefix = group .. 'attack'
    local right, left = prefix .. 'right', prefix .. 'left'
    return if sequence % 2 == 1 then {right, left, prefix .. 'power'} else {left, right, prefix .. 'power'}
end

-- Always use the world clip for authoritative impact timing, independent of the camera.
function Animation.ImpactTime(service, record, weaponType, sequence)
    local directory = body
    if record and record:IsA('TES4CreatureRecord') then
        directory = record.Model:gsub('\\', '/'):match('^.*/') or ''
    end
    for _, clip in AttackClips(groups[weaponType] or 'handtohand', sequence) do
        local events = service:GetAnimationEvents('meshes/' .. directory .. clip .. '.kf', 0, 10)
        local start = 0
        for _, event in events do
            local name = event.Text:lower()
            if name == 'start' then
                start = event.Time
            elseif name == 'hit' then
                return math.max(0, event.Time - start)
            end
        end
    end
    return 0
end

-- Higher priorities interrupt lower layers. A one-shot owns the upper body
-- until it finishes, even when the final blow ends combat.
function Animation.SelectPose(stance, blocking, weaponType, previous, finished, available, attack, down)
    if down then
        return nil, false, 0, 'Full'
    end
    local group = groups[weaponType] or 'handtohand'
    local draw = group .. 'equip'
    local lower = group .. 'unequip'
    local fullBody = available.CombatWalkforward or (available.handtohandattackpower and not available.handtohandattackright)
    local layer = if fullBody then 'Full' else 'Upper'
    if attack then
        for _, clip in AttackClips(group, attack) do
            if available[clip] then
                return clip, false, 5, layer
            end
        end
    elseif not finished and previous:find('attack', 1, true) then
        return previous, false, 5, layer
    end

    if stance ~= 'Weapon' then
        if previous ~= '' and available[lower] and (previous ~= lower or not finished) then
            return lower, false, 2, 'Upper'
        end
        return nil, false, 0, 'Upper'
    end

    if blocking and available[group .. 'blockidle'] then
        return group .. 'blockidle', true, 3, 'Upper'
    elseif available[draw] and (previous == '' or previous == lower or (previous == draw and not finished)) then
        return draw, false, 2, 'Upper'
    end
    return group .. 'idle', true, 1, layer
end

function Animation.OnKey(event)
    local key = event:lower():match('^%s*(%a+)')
    if key == 'attach' then
        return true
    elseif key == 'detach' then
        return false
    end
    return nil
end

local function AirMotion(action, stance, weaponType, available)
    if stance == 'Weapon' then
        local name = action .. ':' .. (groups[weaponType] or 'handtohand')
        if available[name] then
            return name
        end
    end

    return if available[action] then action else nil
end

function Animation.SelectMotion(speed, turn, previous, running, forward, right, sneak, grounded, vertical,
    depth, finished, available, stance, weaponType, view, idleMotion, down)
    if down then
        if available.Death or available.DeathIdle then
            return if available.Death then 'Death' else 'DeathIdle', false, false, 6, 0.55
        end
        -- Rigs without a death clip roll onto their side and hold the pose.
        return 'Idle', false, false, 6, 0.45, math.pi / 2
    end
    local moving = speed > (if previous == 'Idle' then 5 else 2)
    local swimming = depth > 80
    if not swimming then
        local phase = previous:match('^%a+')
        local action
        if not grounded then
            if (phase == 'Jump' and not finished) or (phase ~= 'Jump' and phase ~= 'Fall' and vertical > 0) then
                action = AirMotion('Jump', stance, weaponType, available)
            end
            if action then
                return action, false, false, 4
            end
            action = AirMotion('Fall', stance, weaponType, available)
            if action then
                return action, false, true, 4
            end
        elseif phase == 'Jump' or phase == 'Fall' or (phase == 'Land' and not finished) then
            if available['Land:creature'] then
                action = 'Land:creature'
            elseif not moving then
                action = AirMotion('Land', stance, weaponType, available)
            end
            if action then
                return action, false, false, 4
            end
        end
    end

    if view then
        return 'Idle', false, true
    end

    -- A quadruped's front legs share the spine branch with the idle pose.
    -- Keep the whole gait above idle and below the actual strike.
    local combat = stance == 'Weapon' and available.CombatWalkforward
    if moving then
        local direction = if math.abs(right) > math.abs(forward) then (if right < 0 then 'left' else 'right')
            else (if forward < 0 then 'backward' else 'forward')
        local gait = if swimming then (if running then 'SwimFast' else 'Swim')
            elseif sneak then 'Sneak' elseif running then 'Run' else 'Walk'
        local action = gait .. direction
        if not available[action] and running and available['Sprint' .. direction] then
            action = 'Sprint' .. direction
        end
        if not available[action] then
            action = if available[gait .. 'forward'] then gait .. 'forward' else 'Walkforward'
        end
        if combat and available['Combat' .. action] then
            return 'Combat' .. action, true, true, 3
        end
        if available[action] then
            return action, true, true, if combat then 3 elseif swimming then 2 else 0
        end
    elseif math.abs(turn) > 0.3 and not swimming then
        local action = if turn < 0 then 'TurnLeft' else 'TurnRight'
        if combat and available['Combat' .. action] then
            return 'Combat' .. action, false, true, 3
        end
        return action, false, true, if combat then 3 else 0
    end

    if idleMotion and not swimming and not sneak and speed <= 2 and (previous ~= idleMotion or not finished) then
        return idleMotion, false, false
    end
    return if swimming then 'SwimIdle' elseif sneak then 'SneakIdle' else 'Idle', false, true, if swimming then 2 else 0
end

return Animation
