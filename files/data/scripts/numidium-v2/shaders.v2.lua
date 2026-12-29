local Game = require('scripts.numidium-v2.game')
local Services = Numidium.Services

if not Game or not Game.ShaderTheme then
    return
end

Services.RunService.EngineReady:Connect(function()
    if Services.ShaderService then
        local Shaders = require('scripts.numidium-v2.ui.shaders')
        Shaders.new(Game)
    end
end)
