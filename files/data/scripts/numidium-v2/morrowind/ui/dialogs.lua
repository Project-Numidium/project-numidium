local Dialogs = {}

function Dialogs.CreateWorldNameDialog(parent, accept, cancel)
    local NameDialog = require('scripts.numidium-v2.morrowind.ui.multiplayer.dialogs')
    local dialog = NameDialog.new(parent)

    dialog:Name('NewGame', 'WorldNameHint', 'MPWorldName', 'CreateWorld', accept)
    dialog.OnCancel = cancel

    return dialog
end

function Dialogs.CreateMultiplayer(controller)
    local Menu = require('scripts.numidium-v2.morrowind.ui.multiplayer.menu')
    return Menu.new(controller)
end

function Dialogs.CreateSession(parent, resume)
    local Session = require('scripts.numidium-v2.morrowind.ui.multiplayer.session')
    return Session.new(parent, resume)
end

function Dialogs.CreateLoadDialog()
    local LoadDialog = require('scripts.numidium-v2.morrowind.ui.load_game.dialog')
    return LoadDialog.new()
end

function Dialogs.CreateSaveDialog()
    local SaveDialog = require('scripts.numidium-v2.morrowind.ui.save_game.dialog')
    return SaveDialog.new()
end

function Dialogs.CreateOptions()
    local SettingsShell = require('scripts.numidium-v2.morrowind.ui.options.settings_shell')
    return SettingsShell.new()
end

return table.freeze(Dialogs)
