local Placement = {}

local minimumNormalZ = math.cos(math.rad(30))
local surfaceTolerance = 2

function Placement.IsSurface(hit)
    return hit ~= nil and hit.Normal.Unit.Z > minimumNormalZ
end

function Placement.GetOrigin(actor, Vector3)
    return actor.Position + Vector3.new(0, 0, actor.CollisionHeight)
end

function Placement.ResolveDrop(actor, point, Vector3, reach)
    local feet = actor.Position
    local up = Vector3.new(0, 0, 1)

    if not point then
        local start = feet + up * 20
        local ground = actor:RaycastInteraction(start, start - up * 1000000)

        return if ground then ground.Position else feet
    end

    -- The camera and projection are client-side. Validate the requested surface in the actor's scene.
    local eyes = Placement.GetOrigin(actor, Vector3)

    if (point - eyes).Magnitude > reach then
        return false
    end

    local offset = up * surfaceTolerance
    local surface = actor:RaycastInteraction(point + offset, point - offset)

    if not Placement.IsSurface(surface) or (surface.Position - eyes).Magnitude > reach then
        return false
    end

    if actor:RaycastInteraction(eyes, surface.Position + up * 0.5) then
        return false
    end

    return surface.Position
end

return table.freeze(Placement)
