local Game = require('scripts.numidium-v2.game')

if Game and Game.StartControls then
    Numidium.Services.RunService.EngineReady:Connect(Game.StartControls)
end
