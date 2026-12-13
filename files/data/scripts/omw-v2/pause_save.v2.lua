local Services = OpenMW.Services
local PauseDialog = require('scripts.omw-v2.ui.pause_dialog')

PauseDialog.new(Services.MenuService.SaveRequested, {
    CanOpen = function() return Services.SaveService:CanSave() end,
    Create = function()
        return require('scripts.omw-v2.ui.save_game.dialog').new()
    end,
})
