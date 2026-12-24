local UI = Numidium.UI
local Layout = require('scripts.numidium-v2.ui.layout')
local SettingToggle = require('scripts.numidium-v2.morrowind.ui.options.setting_toggle')

local GameplaySettings = {}

function GameplaySettings.new()
    local rows = Layout.Column(nil, 2, UI.Insets.new(8, 4, 8, 4))
    rows.FlexAlignItems = Numidium.Enum.Alignment.Stretch

    local toggle = SettingToggle.new(rows, {
        Group = Numidium.Services.SettingsService.Gameplay,
        Name = 'HighlightOwnedItems',
        LabelKey = 'HighlightOwnedItems',
    })

    SettingToggle.new(rows, {
        Group = Numidium.Services.SettingsService.Gameplay,
        Name = 'ShowEnchantChance',
        LabelKey = 'ShowEnchantChance',
    })

    return {
        Root = rows,
        Focus = function() toggle.Root:Focus() end,
    }
end

return table.freeze(GameplaySettings)
