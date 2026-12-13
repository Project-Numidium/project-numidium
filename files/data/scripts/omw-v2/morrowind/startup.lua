local Startup = {}
Startup.Dialogs = require('scripts.omw-v2.morrowind.ui.dialogs')

function Startup.StartTitle()
    local TitleScreen = require('scripts.omw-v2.morrowind.ui.title_screen')
    local title = TitleScreen.new()

    title:Mount()
end

return table.freeze(Startup)
