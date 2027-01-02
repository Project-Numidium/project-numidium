-- Only the server receives accepted airborne steps. Their durations can differ
-- from the simulation tick, particularly when advancing a local character.
local FallDamage = {}

function FallDamage.Connect(simulation, records)
    local function Number(id, default)
        local record = records:GetRecord(id)
        return if record and type(record.Value) == 'number' then record.Value else default
    end

    local minimumTime = math.max(0, Number('fJumpFallTimeMin', 0.2))
    local timeMult = Number('fJumpFallTimeMult', 80)
    local skillBase = Number('fJumpFallSkillBase', 1.25)
    local skillMult = Number('fJumpFallSkillMult', -0.01)
    -- Approximate the stock short-fall gate with a shared descent speed.
    -- The landing step alone can be shortened by contact with the floor.
    local minimumSpeed = math.max(0, Number('fJumpFallVelocityMin', 600))
    local falls = setmetatable({}, {__mode = 'k'})

    simulation.AirborneStep:Connect(function(actor, dz, wasGrounded, grounded, launched, seconds)
        local fall = falls[actor]
        falls[actor] = nil
        if actor.Life.IsDead or actor.IsSwimming or actor.IsFlying or actor.IsGodMode then
            return
        end

        if wasGrounded or launched or not fall then
            fall = {Drop = 0, Seconds = 0, PeakSpeed = 0}
        end
        fall.Drop -= dz
        if dz < 0 and seconds > 0 then
            fall.Seconds += seconds
            fall.PeakSpeed = math.max(fall.PeakSpeed, -dz / seconds)
        end
        if not grounded then
            falls[actor] = fall
            return
        end

        -- Do not penalize a jump back to its takeoff surface.
        if fall.Drop <= 0 or fall.Seconds <= minimumTime or fall.PeakSpeed < minimumSpeed then
            return
        end

        local skill = math.clamp(actor.Skills.Acrobatics.Level, 0, 255)
        local base = (fall.Seconds - minimumTime) * timeMult
        local damage = math.max(0, base) * math.max(0, skillBase + skill * skillMult / 100)

        if damage > 0 then
            actor.Life:Damage(damage)
        end
    end)
end

return FallDamage
