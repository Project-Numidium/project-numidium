local Game = require('scripts.numidium-v2.game')
local Services = Numidium.Services

if not Game or not Game.ShaderTheme then
    return
end

Services.RunService.EngineReady:Connect(function()
    if Services.ShaderService then
        if Services.LightingService then
            Services.LightingService:SetLightOverrides(Game.LightOverrides)
            Services.LightingService:SetFoliagePatterns(Game.FoliagePatterns or {})
        end

        local Shaders = require('scripts.numidium-v2.ui.shaders')
        Shaders.new(Game)
    end
end)
