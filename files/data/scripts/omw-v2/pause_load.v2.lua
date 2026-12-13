local Services = OpenMW.Services
local Game = require('scripts.omw-v2.game')
local PauseDialog = require('scripts.omw-v2.ui.pause_dialog')

PauseDialog.new(Services.MenuService.LoadRequested, {
    Create = Game.Dialogs.CreateLoadDialog,
})
