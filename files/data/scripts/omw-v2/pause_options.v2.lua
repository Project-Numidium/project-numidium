local Services = OpenMW.Services
local PauseDialog = require('scripts.omw-v2.ui.pause_dialog')

PauseDialog.new(Services.MenuService.OptionsRequested, {
    Reuse = true,
    Create = function()
        return require('scripts.omw-v2.ui.options.settings_shell').new()
    end,
})
