local Services = Numidium.Services
local ProjectileVisuals = require('scripts.numidium-v2.morrowind.projectile_visuals')
local CombatFeedback = {}
CombatFeedback.__index = CombatFeedback

local sounds = {
    Failed = 'Spell Failure Destruction',
}

function CombatFeedback.new()
    local self = setmetatable({}, CombatFeedback)
    self.Actor = Services.PlayerService.LocalPlayer.Actor

    return self
end

function CombatFeedback:OnCombatEvent()
    local event = self.Actor:GetAttribute('CombatEvent')
    local sound = sounds[event]

    if sound then
        Services.SoundService.playSound(sound)
    end
end

function CombatFeedback:Mount()
    ProjectileVisuals.Mount()
    local combat = Services.CombatService
    local selection = Services.ReplicationService:GetEvent('Numidium.MagicSelection')

    local function SendSelection()
        local id, item = combat:GetSelectedMagic()
        selection:FireServer(id or '', item == true)
    end

    combat.SelectedMagicChanged:Connect(SendSelection)

    if combat:GetSelectedMagic() then
        SendSelection()
    end

    self.Actor:GetAttributeChangedSignal('CombatRevision'):Connect(function()
        self:OnCombatEvent()
    end)
end

return CombatFeedback
