local Game = require('scripts.omw-v2.game')

if not Game then
    return
end

local Services = OpenMW.Services
local PauseDialog = require('scripts.omw-v2.ui.pause_dialog')

PauseDialog.new(Services.MenuService.OptionsRequested, {
    Reuse = true,
    Create = Game.Dialogs.CreateOptions,
})
