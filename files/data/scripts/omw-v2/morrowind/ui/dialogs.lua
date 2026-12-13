local Dialogs = {}

function Dialogs.CreateLoadDialog()
    local LoadDialog = require('scripts.omw-v2.morrowind.ui.load_game.dialog')
    return LoadDialog.new()
end

function Dialogs.CreateSaveDialog()
    local SaveDialog = require('scripts.omw-v2.morrowind.ui.save_game.dialog')
    return SaveDialog.new()
end

function Dialogs.CreateOptions()
    local SettingsShell = require('scripts.omw-v2.morrowind.ui.options.settings_shell')
    return SettingsShell.new()
end

return table.freeze(Dialogs)
