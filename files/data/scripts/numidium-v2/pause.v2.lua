local Game = require('scripts.numidium-v2.game')

if Game and Game.StartPauseMenu then
    Numidium.Services.RunService.EngineReady:Connect(Game.StartPauseMenu)
end
