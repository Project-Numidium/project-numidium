local devices = require('devices')
local Equipment = require('equipment')
local controller = require('animation_controller').new()
local gear = { CarriedRight = {}, LeftRing = {}, Ammunition = { Type = 12 } }

function gear:GetRecord(slot)
    return self[slot]
end

assert(Equipment.PreferredSlot(gear, {'CarriedRight'}) == 'CarriedRight')
assert(Equipment.PreferredSlot(gear, {'LeftRing', 'RightRing'}) == 'RightRing')
assert(Equipment.PreferredSlot(gear, {}) == nil)

local actor = { Equipment = gear }
local reports = {}
controller.ReleaseEvent = {
    FireServer = function(_, sequence, x, y, z, firstPerson, released)
        table.insert(reports, {sequence, x, y, z, firstPerson, released})
    end,
}
actor.LastCombatRequest = 4

function actor:GetAttribute(key)
    return self[key]
end

local animator = {
    Position = Numidium.Vector3.new(100, 200, 300),
    Actor = actor, Stance = 'Weapon', EquipmentGroup = 'bowandarrow', EquipmentSuffix = '',
    IsValid = true, FirstPerson = true, Grounded = true, Speed = 0, TurnSpeed = 0, SimulationTime = 1,
}

function devices.Services.AnimationService:GetAnimators()
    return {animator}
end

function animator:HasAnimation(name)
    return name == self.EquipmentGroup
end

function animator:SetEquipmentAnimation() end
function animator:SetAimPose(weight, aiming)
    self.PitchWeight, self.Aiming = weight, aiming
end

function animator:LoadAnimation(name)
    local track = { Name = name, Length = 2 }

    function track:GetKeyTime(key)
        return ({['shoot attach'] = 0.5, ['shoot release'] = 0.25, ['shoot follow attach'] = 1.5,
            ['shoot min attack'] = 1, ['shoot follow start'] = 0.5})[key]
    end

    function track:SetBlendPriority() end
    function track:Stop()
        self.IsPlaying = false
    end

    function track:Play(progress)
        self.Progress = progress or 0
        self.IsPlaying = true
        animator.Track = self
    end

    return track
end

local function Check(phase, progress, visible)
    actor.Animation = phase and animator.EquipmentGroup
    actor.AnimationStart = phase and 1
    actor.AttackType = phase and 'shoot'
    actor.AttackPhase = phase
    actor.AttackStrength = 1
    controller:Update(0)
    animator.Track.Progress = progress
    controller:Update(0)
    assert(animator.ShowAmmunition == visible)
end

Check(nil, 0, false)
Check('Windup', 0.2, false)
Check('Windup', 0.25, true)
assert(animator.Aiming and animator.PitchWeight == 0.5)
Check('Hold', 1, true)
assert(animator.PitchWeight == 1)
Check(nil, 0, false)
assert(not animator.Aiming and animator.PitchWeight == 0)
Check('Windup', 0.8, true)
animator.IsLocal = true
animator.AmmunitionPosition = Numidium.Vector3.new(103, 219, 360)
Check('Strike', 0.1, true)
assert(#reports == 1 and reports[1][1] == 4 and reports[1][4] == 60)
animator.AmmunitionPosition = Numidium.Vector3.new(104, 220, 361)
Check('Strike', 0.125, false)
assert(#reports == 2 and reports[2][2] == 4 and reports[2][3] == 20 and reports[2][4] == 61)
assert(reports[1][5] and not reports[1][6] and reports[2][5] and reports[2][6])
animator.IsLocal = false
animator.FirstPerson = false
animator.EquipmentGroup = 'crossbow'
Check(nil, 0, false)
gear.Ammunition.Type = 13
Check(nil, 0, true)
Check('Strike', 0.5, false)
Check('Strike', 0.75, true)
gear.Ammunition = nil
Check('Strike', 0.9, false)
animator.EquipmentGroup = 'throwweapon'
Check(nil, 0, false)
Check('Strike', 0.1, false)
assert(animator.ShowEquipment)
Check('Strike', 0.2, false)
assert(not animator.ShowEquipment)
Check('Strike', 0.8, false)
assert(animator.ShowEquipment)
assert(#reports == 2)
