local Diagnostics = require('scripts.numidium-v2.ui.diagnostics')

Numidium.Services.RunService.EngineReady:Connect(function()
    Numidium.Services.UIService:UsePassiveOverlayLayer()
    Diagnostics.new()
end)
