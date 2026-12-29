local Diagnostics = require('scripts.numidium-v2.ui.diagnostics')

Numidium.Services.RunService.EngineReady:Connect(function()
    Diagnostics.new()
end)
