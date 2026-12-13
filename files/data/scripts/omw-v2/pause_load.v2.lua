local Services = OpenMW.Services
local PauseDialog = require('scripts.omw-v2.ui.pause_dialog')

PauseDialog.new(Services.MenuService.LoadRequested, {
    Create = function()
        return require('scripts.omw-v2.ui.load_game.dialog').new()
    end,
})
