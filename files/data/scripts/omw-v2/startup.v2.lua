local Game = require('scripts.omw-v2.game')

if not Game then
    error('No recognized content file loaded.')
end

OpenMW.Services.RunService.EngineReady:Connect(Game.StartTitle)
