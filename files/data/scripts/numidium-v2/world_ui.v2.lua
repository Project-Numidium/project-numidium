local Game = require('scripts.numidium-v2.game')
local LightingService = Numidium.Services.LightingService

if LightingService then
    LightingService:SetEnvironment(nil)
    LightingService:SetLightVolumes(nil)
    LightingService:SetProfile(if Game then Game.LightingProfile else nil)
end

if Game and Game.StartWorldUI then
    Game.StartWorldUI()
end
