local I = require('numidium.interfaces')
local storage = require('numidium.storage')

I.Settings.registerPage({
    key = 'NumidiumMusic',
    l10n = 'NumidiumMusic',
    name = 'Music',
    description = 'settingsPageDescription',
})

I.Settings.registerGroup({
    key = "SettingsNumidiumMusic",
    page = 'NumidiumMusic',
    l10n = 'NumidiumMusic',
    name = 'musicSettings',
    permanentStorage = true,
    order = 0,
    settings = {
        {
            key = 'CombatMusicEnabled',
            renderer = 'checkbox',
            name = 'CombatMusicEnabled',
            description = 'CombatMusicEnabledDescription',
            default = true,
        }
    },
})
