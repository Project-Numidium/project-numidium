-- Caller-owned state. The simulation and presentation clocks can advance independently.
local ProjectileService, Vector3 = ...

function ProjectileService:Create(position, velocity, acceleration, radius, lifetime)
    assert(radius >= 0 and radius < math.huge and lifetime > 0 and lifetime < math.huge)

    return {
        Position = position,
        Velocity = velocity,
        Acceleration = acceleration,
        Radius = radius,
        Remaining = lifetime,
    }
end

function ProjectileService:Destroy(flight)
    flight.Remaining = 0
end

function ProjectileService:Sample(flight, seconds)
    local dt = math.clamp(seconds, 0, flight.Remaining)
    local velocity = flight.Velocity + flight.Acceleration * dt

    return flight.Position + (flight.Velocity + velocity) * (0.5 * dt), velocity
end

-- First contact between two swept spheres, in seconds from the start of a step.
function ProjectileService:ContactTime(first, second, seconds)
    local duration = math.min(seconds, first.Remaining, second.Remaining)
    if duration <= 0 then
        return nil
    end

    local radius = first.Radius + second.Radius
    local relative = first.Position - second.Position
    local elapsed = 0
    local step = if (first.Acceleration - second.Acceleration).Magnitude > 0 then 1 / 60 else duration

    while elapsed < duration do
        local finish = math.min(duration, elapsed + step)
        local offset = self:Sample(first, finish) - self:Sample(second, finish)
        local movement = offset - relative
        local c = relative:Dot(relative) - radius * radius

        if c <= 0 then
            return elapsed
        end

        local a = movement:Dot(movement)
        local b = relative:Dot(movement)
        local discriminant = b * b - a * c

        if b < 0 and discriminant >= 0 then
            local fraction = c / (math.sqrt(discriminant) - b)

            if fraction <= 1 then
                return elapsed + fraction * (finish - elapsed)
            end
        end

        relative = offset
        elapsed = finish
    end

    return nil
end

-- Sweep each chord of the trajectory. Limit curvature error even on a long simulation tick.
function ProjectileService:Advance(flight, delta, physics, options, plane)
    assert(delta >= 0 and delta < math.huge)

    local left = math.min(delta, flight.Remaining)
    local duration = left
    local interval = if flight.Acceleration.Magnitude > 0 then 1 / 60 else left

    while left > 0 do
        local dt = math.min(left, interval)
        local start = flight.Position
        local finish, velocity = self:Sample(flight, dt)
        local hit

        if physics and (finish - start).Magnitude > 0 then
            if flight.Radius > 0 then
                hit = physics:Spherecast(start, finish, flight.Radius, options)
            else
                hit = physics:Raycast(start, finish, options)
            end
        end

        if plane and finish.Z <= plane and start.Z > plane then
            local fraction = (start.Z - plane) / (start.Z - finish.Z)

            if not hit or fraction < hit.Fraction then
                hit = {
                    Fraction = fraction,
                    Distance = (finish - start).Magnitude * fraction,
                    Position = start + (finish - start) * fraction,
                    Normal = Vector3.new(0, 0, 1),
                    Plane = true,
                }
            end
        end

        if hit then
            flight.Position = hit.Position
            flight.Velocity += flight.Acceleration * (dt * hit.Fraction)
            self:Destroy(flight)
            return hit, duration - left + dt * hit.Fraction
        end

        flight.Position = finish
        flight.Velocity = velocity
        flight.Remaining -= dt
        left -= dt
    end

    return nil, duration
end
