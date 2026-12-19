local TitleColumn = require('scripts.numidium-v2.ui.title_column')
local MenuButton = require('scripts.numidium-v2.morrowind.ui.menu_button')

local TitleActions = {}

function TitleActions.new(showCredits)
    local actions = TitleColumn.new()

    actions.NewGame = MenuButton.new(actions, 'NewGame')
    actions.Load, actions.LoadRow = MenuButton.new(actions, 'LoadGame')
    if Numidium.Services.NetworkService then
        actions.Multiplayer = MenuButton.new(actions, 'Multiplayer')
    end
    actions.Options = MenuButton.new(actions, 'Options')

    if showCredits then
        actions.Credits = MenuButton.new(actions, 'Credits')
    end

    actions.Exit = MenuButton.new(actions, 'Exit')

    return actions
end

return table.freeze(TitleActions)
