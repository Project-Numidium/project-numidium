local Game = require('scripts.numidium-v2.game')

if not Game then
    error('No recognized content file loaded.')
end

Numidium.Services.RunService.EngineReady:Connect(function()
    Game.Initialize()
    Game.StartTitle()
end)
