local Services = Numidium.Services
local ProjectileVisuals = require('scripts.numidium-v2.morrowind.projectile_visuals')
local CombatFeedback = {}

function CombatFeedback.Mount()
    ProjectileVisuals.Mount()
    local combat = Numidium.MorrowindServices.CombatService
    local selection = Services.ReplicationService:GetEvent('Numidium.MagicSelection')

    local function SendSelection()
        local id, item = combat:GetSelectedMagic()
        selection:FireServer(id or '', item == true)
    end

    combat.SelectedMagicChanged:Connect(SendSelection)

    if combat:GetSelectedMagic() then
        SendSelection()
    end
end

return CombatFeedback
