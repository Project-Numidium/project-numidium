local Game = require('scripts.numidium-v2.game')

if Game then
    Numidium.Services.RunService.EngineReady:Connect(Game.StartPauseMenu)
end
