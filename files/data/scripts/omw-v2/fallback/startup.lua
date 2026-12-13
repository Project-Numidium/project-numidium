local Startup = {}

-- Reuse the existing dialogs until the game supplies its own UI.
Startup.Dialogs = require('scripts.omw-v2.morrowind.ui.dialogs')

function Startup.StartTitle()
    local TitleMenu = require('scripts.omw-v2.ui.title_menu')
    local TitleColumn = require('scripts.omw-v2.ui.title_column')
    local LocalizeMenu = OpenMW.Services.L10NService.GetContext('LuaV2Title')

    local actions = TitleColumn.new()
    actions.NewGame = actions:CreateTextButton(LocalizeMenu('NewGame'))
    actions.Load, actions.LoadRow = actions:CreateTextButton(LocalizeMenu('LoadGame'))
    actions.Multiplayer = actions:CreateTextButton(LocalizeMenu('Multiplayer'))
    actions.Options = actions:CreateTextButton(LocalizeMenu('Options'))
    actions.Exit = actions:CreateTextButton(LocalizeMenu('Exit'))

    local title = TitleMenu.new(actions, Startup.Dialogs, {
        LogoSetting = 'Movies_Game_Logo',
        Background = 'video/menu_background.bik',
    })

    title:Mount()
end

return table.freeze(Startup)
