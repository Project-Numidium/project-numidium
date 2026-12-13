local Services = OpenMW.Services
local Game = require('scripts.omw-v2.game')
local PauseDialog = require('scripts.omw-v2.ui.pause_dialog')

PauseDialog.new(Services.MenuService.OptionsRequested, {
    Reuse = true,
    Create = Game.Dialogs.CreateOptions,
})
