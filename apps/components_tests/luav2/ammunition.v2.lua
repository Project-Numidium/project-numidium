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

function actor:GetAttribute(key)
    return self[key]
end

local animator = {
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

function animator:LoadAnimation(name)
    local track = { Name = name, Length = 2 }

    function track:GetKeyTime(key)
        return ({['shoot attach'] = 0.5, ['shoot release'] = 0.25, ['shoot follow attach'] = 1.5})[key]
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
Check('Hold', 1, true)
Check(nil, 0, false)
Check('Windup', 0.8, true)
Check('Strike', 0.1, true)
Check('Strike', 0.125, false)
animator.FirstPerson = false
animator.EquipmentGroup = 'crossbow'
Check(nil, 0, false)
gear.Ammunition.Type = 13
Check(nil, 0, true)
Check('Strike', 0.5, false)
Check('Strike', 0.75, true)
gear.Ammunition = nil
Check('Strike', 0.9, false)
