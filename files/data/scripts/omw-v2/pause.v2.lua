local Game = require('scripts.omw-v2.game')

if Game then
    OpenMW.Services.RunService.EngineReady:Connect(Game.StartPauseMenu)
end
