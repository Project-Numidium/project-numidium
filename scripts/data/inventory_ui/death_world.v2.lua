local Game = require('scripts.numidium-v2.game')
Game.StartWorldUI()

local Services = Numidium.Services
local actor = Services.PlayerService.LocalPlayer.Actor
local ready = false
local played = false

Services.RunService.PreRender:Connect(function()
    local animator = actor.Animator

    if not animator or played then
        return
    end

    if animator.FirstPerson and animator.Stance == 'Weapon' and actor.Equipment:GetItem('CarriedRight') then
        ready = true
    end

    if actor:GetAttribute('Dead') and not animator.FirstPerson and animator.BaseAnimation:find('death')
        and animator.UpperAnimation:find('death') then
        assert(ready, 'Did not start in the first-person weapon stance')
        played = true
        print('FULL_BODY_DEATH')
    end
end)
