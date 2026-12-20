local Services = Numidium.Services
local InventoryService = Services.InventoryService
local actor = Services.PlayerService.LocalPlayer.Actor
local animator = assert(actor.Animator)
local AnimationController = require('scripts.numidium-v2.morrowind.animation_controller')
local controller = AnimationController.new()

controller:Mount()

local poses = {
    {'chargen dagger', 'idle1h'}, {'iron longsword', 'idle1h'}, {'iron claymore', 'idle2c'},
    {'iron club', 'idle1h'}, {'iron warhammer', 'idle2c'}, {'steel staff', 'idle2w'},
    {'iron spear', 'idle2w'}, {'iron war axe', 'idle1h'}, {'iron battle axe', 'idle2c'},
    {'long bow', 'idle1h'}, {'steel crossbow', 'idlecrossbow'}, {'iron throwing knife', 'idle1h'},
}

local function Equip(name, slot)
    for _, item in actor.Inventory:GetItems() do
        if item.Record.RecordId == name then
            assert(InventoryService:Request('Use', item, 1, nil, slot))
            return
        end
    end

    for _, item in actor.Inventory:GetItems() do
        print('Test inventory', item.Record.RecordId)
    end

    error('Missing weapon ' .. name)
end

local index = 1
local frame = 0
local drawn = false
local ready = false
local walkingAttack = false
local firstPerson = false
local turnedInFirstPerson = false
local sheathed = false
local lastPose
local lastBase
local waiting = false

InventoryService.Resolved:Connect(function(result)
    assert(result.Applied, 'Weapon change failed')
end)

Services.RunService.PreRender:Connect(function()
    frame += 1

    if frame < 8 or index > #poses then
        return
    end

    if frame == 8 then
        Equip('torch', 'CarriedLeft')
        return
    end

    local item = actor.Equipment:GetItem('CarriedRight')
    local name, expected = table.unpack(poses[index])

    if not item then
        if not waiting then
            Equip(name, 'CarriedRight')
            waiting = true
        end

        return
    elseif item.Record.RecordId ~= name then
        return
    end

    local pose = animator.UpperAnimation

    if lastPose ~= pose or lastBase ~= animator.BaseAnimation then
        print('Weapon test', name, pose, animator.BaseAnimation, animator.FirstPerson, animator.ShowEquipment)
        lastPose = pose
        lastBase = animator.BaseAnimation
    end

    if index == 1 then
        if animator.FirstPerson and math.abs(animator.TurnSpeed) > 0.45 then
            assert(not pose:find('turn') and not animator.BaseAnimation:find('turn'),
                'Standing turns should not animate the first-person arms')
            turnedInFirstPerson = true
        end

        if not animator.FirstPerson then
            drawn = drawn or (pose == 'weapononehand' and animator.BaseAnimation == pose and not animator.ShowEquipment)
            ready = ready or (pose == 'idle1h' and animator.ShowEquipment)
            walkingAttack = walkingAttack or (pose == 'weapononehand' and animator.BaseAnimation == 'walkforward1h')
        elseif ready and pose == 'idle1h' and animator.ShowEquipment then
            firstPerson = true
        elseif firstPerson and animator.Stance == 'Nothing' and not animator.ShowEquipment then
            sheathed = true
        end

        if not sheathed then
            return
        end
    end

    if pose == expected and animator.ShowEquipment and animator.Stance == 'Weapon' then
        assert(actor.Equipment:GetItem('CarriedLeft'), 'Lost the equipped torch')
        assert(animator.ShowOffhand == not animator.EquipmentTwoHanded, 'Wrong offhand visibility with ' .. name)
        print('Verified ready pose', name, pose)
        index += 1

        if index > #poses then
            assert(drawn and ready and walkingAttack, 'Expected full-body draw and a moving upper-body swing')
            assert(turnedInFirstPerson, 'Expected a first-person turn with the weapon drawn')
            print('WEAPONS_PASSED')
            return
        end

        assert(InventoryService:Request('Unequip', item, 1, nil, 'CarriedRight'))
        waiting = false
    end
end)
