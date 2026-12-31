local Animation = {}
local groups = {[0] = 'onehand', 'twohand', 'onehand', 'twohand', 'staff', 'bow'}
local directions = {'forward', 'backward', 'left', 'right'}

local function Poses(directory)
    local poses = {}
    for _, group in {'handtohand', 'onehand', 'twohand', 'staff', 'bow'} do
        for _, suffix in {'idle', 'blockidle', 'equip', 'unequip'} do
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
        Add(action, suffix)
        if not creature then
            for _, group in {'handtohand', 'onehand', 'twohand', 'staff', 'bow'} do
                Add(action .. ':' .. group, group .. suffix)
            end
        end
    end
    if view then
        return motions
    end

    Add('Idle', 'idle')
    Add('SneakIdle', 'sneakidle')
    Add('SwimIdle', 'swimidle')
    Add('TurnLeft', if creature then 'turnleft' else 'walkturnleft')
    Add('TurnRight', if creature then 'turnright' else 'walkturnright')
    for _, direction in directions do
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

-- Higher priorities interrupt lower layers. A one-shot owns the upper body
-- until it finishes or the requested stance reverses.
function Animation.SelectPose(stance, blocking, weaponType, previous, finished, available)
    local group = groups[weaponType] or 'handtohand'
    local draw = group .. 'equip'
    local lower = group .. 'unequip'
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
    return group .. 'idle', true, 1, 'Upper'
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
    depth, finished, available, stance, weaponType, view, idleMotion)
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
            action = AirMotion('Land', stance, weaponType, available)
            if action then
                return action, false, false, 4
            end
        end
    end

    if view then
        return 'Idle', false, true
    end

    if speed > (if previous == 'Idle' then 5 else 2) then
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
        if available[action] then
            return action, true, true, if swimming then 2 else 0
        end
    elseif math.abs(turn) > 0.3 and not swimming then
        return if turn < 0 then 'TurnLeft' else 'TurnRight', false, true
    end

    if idleMotion and not swimming and not sneak and speed <= 2 and (previous ~= idleMotion or not finished) then
        return idleMotion, false, false
    end
    return if swimming then 'SwimIdle' elseif sneak then 'SneakIdle' else 'Idle', false, true, if swimming then 2 else 0
end

return Animation
