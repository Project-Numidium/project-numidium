-- The server supplies the actor's attributes, never the movement request.
local Locomotion = {}
Locomotion.Character = table.freeze({
    -- Fallback when no skeleton is available. Live actors use their model bounds.
    -- Look ahead far enough to prepare the next row even at walking speed.
    ExteriorLookAhead = 8,
    Height = 133,
    Radius = 29.28,
    StepUp = 34,
    StepDown = 62,
    MaxSlope = 46,
    -- Allow the clearance probe to leave a rounded terrain contact. Zero uses native precision.
    UpwardEscape = 0.004,
    Gravity = 9.8 * 64,
    ExtraSteps = true,
})

local gravity = Locomotion.Character.Gravity

function Locomotion.Jump(settings, actor, running, load, fatigue)
    local skill = math.max(0, actor.Acrobatics or 0)
    local multiplier = settings.fjumpacromultiplier or 1
    local impulse = (settings.fjumpacrobaticsbase or 0) + (math.min(skill, 50) / 15) ^ multiplier

    impulse += 3 * math.max(0, skill - 50) * multiplier + (actor.Jump or 0) * 64
    impulse *= (settings.fjumpencumbrancebase or 0) + (settings.fjumpencumbrancemultiplier or 1) * (1 - load)
    impulse *= (settings.ffatiguebase or 1) - (settings.ffatiguemult or 0) * (1 - fatigue)

    if running then
        impulse *= settings.fjumprunmultiplier or 1
    end

    return math.max(0, (impulse + gravity) / 3)
end

function Locomotion.Calculate(settings, actor, input, position, seconds, magnitude)
    local load = math.max(0, actor.Encumbrance or 0)
    local speed = actor.Speed or 40
    local athletics = (actor.Athletics or 5) / 100
    local capacity = math.max(1, actor.MaxFatigue or 160)
    local fatigue = actor.Fatigue or capacity
    local weight = math.max(0, 1 - (settings.fencumberedmoveeffect or 0) * load)
    local flying = (actor.Levitate or 0) > 0
    local swimming = not flying and actor.SwimLevel and position.Z < actor.SwimLevel
    local running = input.Run and not input.Sneak
    local walk = settings.fminwalkspeed + (settings.fmaxwalkspeed - settings.fminwalkspeed) * speed / 100
    local rate = walk * weight
    local expense = nil

    if actor.Dead or actor.Stagger or actor.KnockedDown or load > 1 or (actor.Paralyze or 0) > 0 then
        return 0, 0, flying, swimming, fatigue
    end

    if running then
        rate *= settings.fbaserunmultiplier + athletics * settings.fathleticsrunbonus
        expense = 'ffatiguerun'
    end

    if flying then
        rate = weight * (settings.fminflyspeed + (speed + actor.Levitate) / 100
            * (settings.fmaxflyspeed - settings.fminflyspeed))
    elseif swimming then
        rate *= (1 + (actor.SwiftSwim or 0) / 100) * (settings.fswimrunbase + athletics * settings.fswimrunathleticsmult)
        expense = if running then 'ffatigueswimrun' else 'ffatigueswimwalk'
    elseif input.Sneak then
        rate *= settings.fsneakspeedmultiplier
        expense = 'ffatiguesneak'
    end

    local cost = 0

    if expense and not actor.GodMode then
        cost = ((settings[expense .. 'base'] or 0) + load * (settings[expense .. 'mult'] or 0)) * magnitude
    end

    local recovery = (settings.ffatiguereturnbase or 0) + (settings.ffatiguereturnmult or 0) * (actor.Endurance or 40)
    fatigue = math.clamp(fatigue + (recovery - cost) * seconds, 0, capacity)

    local jump = if input.Sneak or actor.PlayerJumpingDisabled then 0
        else Locomotion.Jump(settings, actor, running, load, fatigue / capacity)

    return math.max(0, rate), jump, flying, swimming, fatigue
end

function Locomotion.Velocity(settings, actor, input, position, seconds, grounded, onSlope)
    local length = math.sqrt(input.Right ^ 2 + input.Forward ^ 2)
    local speed, impulse, flying, swimming, fatigue = Locomotion.Calculate(
        settings, actor, input, position, seconds, math.min(1, length))

    if actor.Storm then
        local wind = actor.WindAngle or 0

        if actor.WindOriginX and actor.WindOriginY then
            wind = math.atan2(position.X - actor.WindOriginX, position.Y - actor.WindOriginY)
        end

        local angle = input.Yaw - wind
        local headwind = math.max(0, -input.Forward * math.cos(angle) + input.Right * math.sin(angle))
        speed *= math.max(0, 1 - headwind * (settings.fstormwalkmult or 0.25))
    end

    local scale = speed / math.max(1, length)
    local jump = 0

    if not swimming and not flying then
        if grounded and not onSlope and input.Jump and impulse > 0 then
            jump = impulse

            if length > 0 and settings.fjumpmovebase then
                jump *= math.sqrt(0.5)
                scale = jump / length
            end
        elseif not grounded and settings.fjumpmovebase then
            local skill = (actor.Acrobatics or 0) / 100
            scale *= math.clamp(settings.fjumpmovebase + (settings.fjumpmovemult or 0) * skill, 0, 1)
        end
    end

    return input.Right * scale, input.Forward * scale, jump, flying, actor.SwimLevel, fatigue
end

return table.freeze(Locomotion)
