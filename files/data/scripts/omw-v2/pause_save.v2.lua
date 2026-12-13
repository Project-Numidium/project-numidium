local Services = OpenMW.Services
local Game = require('scripts.omw-v2.game')
local PauseDialog = require('scripts.omw-v2.ui.pause_dialog')

PauseDialog.new(Services.MenuService.SaveRequested, {
    CanOpen = function() return Services.SaveService:CanSave() end,
    Create = Game.Dialogs.CreateSaveDialog,
})
