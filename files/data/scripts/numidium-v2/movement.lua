-- Trusted movement policy. Jolt and the shared character solver handle all contact queries.
local settings, game = ...
local hasMovementSettings = settings.fminwalkspeed and settings.fmaxwalkspeed and settings.fbaserunmultiplier

if hasMovementSettings then
    return game.Character, function(input, seconds, position, actor, grounded, onSlope)
        return game.Velocity(settings, actor, input, position, seconds, grounded, onSlope)
    end
end

-- Geometry and transport fixtures can run without a game master.
local function DefaultVelocity(input, seconds, position, actor, grounded, onSlope)
    local speed = if input.Sneak then 160 elseif input.Run then 640 else 320
    local length = math.sqrt(input.Right ^ 2 + input.Forward ^ 2)
    local scale = speed / math.max(1, length)
    local jump = if grounded and not onSlope and input.Jump then 350 else 0

    return input.Right * scale, input.Forward * scale, jump, false, nil, nil
end

return nil, DefaultVelocity
