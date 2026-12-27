-- Shared by world preparation, authoritative simulation and client prediction.
local Session = {
    StartingCell = 'ImperialDungeon01',
}

function Session.Start(cell)
    assert(string.lower(cell) == string.lower(Session.StartingCell), 'No player start defined for ' .. cell)
    return 'oblivion.esm:0x7', 'CGPlayerStartMarker'
end

-- Provisional world units and speeds until character bounds and locomotion are calibrated.
local character = table.freeze({
    Radius = 24,
    Height = 128,
    StepUp = 24,
    StepDown = 32,
    MaxSlope = 45,
    Gravity = 784,
    ExtraSteps = false,
})

local function Velocity(input, _seconds, _position, _actor, grounded, onSlope)
    local speed = if input.Sneak then 55 elseif input.Run then 220 else 110
    local scale = speed / math.max(1, math.sqrt(input.Right ^ 2 + input.Forward ^ 2))
    local jump = if input.Jump and grounded and not onSlope then 240 else 0

    return input.Right * scale, input.Forward * scale, jump, false, nil, nil
end

function Session.Movement()
    return character, Velocity
end

local function Reject()
    return 'Reject'
end

function Session.Activation()
    return Reject, 1
end

function Session.Simulation(clock)
    local seconds = clock:GetAttribute('Seconds') or 0

    return function(delta)
        seconds += delta
        clock:SetAttribute('Seconds', seconds, true)
    end
end

return table.freeze(Session)
