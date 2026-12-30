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

local function Motions(directory, creature)
    local motions = {}
    local function Add(name, file)
        motions[name] = directory .. file .. '.kf'
    end

    Add('Idle', 'idle')
    Add('SneakIdle', 'sneakidle')
    Add('SwimIdle', 'swimidle')
    Add('Jump', 'jumpstart')
    Add('Fall', 'jumploop')
    Add('Land', 'jumpland')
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

function Animation.SelectMotion(speed, turn, previous, running, forward, right, sneak, grounded, vertical,
    depth, finished, available)
    local swimming = depth > 80
    if not swimming then
        if not grounded then
            if available.Jump and (vertical > 0 or (previous == 'Jump' and not finished)) and previous ~= 'Fall' then
                return 'Jump', false, false
            elseif available.Fall then
                return 'Fall', false, true
            end
        elseif available.Land and (previous == 'Jump' or previous == 'Fall' or (previous == 'Land' and not finished)) then
            return 'Land', false, false
        end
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

    return if swimming then 'SwimIdle' elseif sneak then 'SneakIdle' else 'Idle', false, true, if swimming then 2 else 0
end

return Animation
