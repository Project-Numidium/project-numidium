-- Only the server receives accepted airborne steps. Their durations can differ
-- from the simulation tick, particularly when advancing a local character.
local FallDamage = {}

function FallDamage.Connect(simulation, records, actors)
    local function Number(id, default)
        local record = records:GetRecord(id)
        return if record and type(record.Value) == 'number' then record.Value else default
    end

    local minimumTime = math.max(0, Number('fJumpFallTimeMin', 0.2))
    local timeBase = Number('fJumpFallTimeBase', 0)
    local timeMult = Number('fJumpFallTimeMult', 80)
    local skillBase = Number('fJumpFallSkillBase', 1.25)
    local skillMult = Number('fJumpFallSkillMult', -0.01)
    local safeDrop = math.max(0, Number('fJumpHeightMin', 64))
    local falls = setmetatable({}, {__mode = 'k'})

    simulation.AirborneStep:Connect(function(actor, dz, wasGrounded, grounded, launched, seconds)
        local fall = falls[actor]
        falls[actor] = nil
        local health = actor:GetAttribute('Health')
        -- This estimate uses player airborne time. Package-driven drops of
        -- placed actors include navigation delays and need a separate model.
        if actor:GetAttribute('ReferenceId') or not health or health <= 0 or actor.IsSwimming or actor.IsFlying
            or actor:GetAttribute('GodMode') or actor:GetAttribute('PlayerControlsDisabled') then
            return
        end

        if wasGrounded or launched or not fall then
            fall = {Drop = 0, Seconds = 0}
        end
        fall.Drop -= dz
        if dz < 0 then
            fall.Seconds += seconds
        end
        if not grounded then
            falls[actor] = fall
            return
        end

        -- Approximate the distance gate with one minimum jump below takeoff.
        -- A normal jump back to the same floor must never injure the actor.
        if fall.Drop <= safeDrop or fall.Seconds <= minimumTime then
            return
        end

        local instance = actors:Player(actor)
        local skill = math.clamp(instance.Skills:GetLevel('Acrobatics'), 0, 255)
        local base = timeBase + timeMult * (fall.Seconds - minimumTime)
        local damage = math.max(0, base) * math.max(0, skillBase + skillMult * skill / 100)

        if damage > 0 then
            instance.Life:Damage(damage)
        end
    end)
end

return FallDamage
