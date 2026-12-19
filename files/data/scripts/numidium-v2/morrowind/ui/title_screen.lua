local VFSService = Numidium.Services.VFSService
local TitleMenu = require('scripts.numidium-v2.ui.title_menu')
local TitleActions = require('scripts.numidium-v2.morrowind.ui.title_actions')
local Dialogs = require('scripts.numidium-v2.morrowind.ui.dialogs')

local media = table.freeze({
    LogoSetting = 'Movies_Morrowind_Logo',
    Logo = 'video/mw_logo.bik',
    IntroSetting = 'Movies_New_Game',
    Intro = 'video/mw_intro.bik',
    Background = 'video/menu_background.bik',
    Artwork = 'textures/menu_morrowind.dds',
    Music = 'music/special/morrowind title.mp3',
    Credits = 'video/mw_credits.bik',
})

-- New characters spawn in Seyda Neen.
local startingCell = 'Esm3ExteriorCell:-2:-9'

local TitleScreen = {}

function TitleScreen.new()
    local actions = TitleActions.new(VFSService.FileExists(media.Credits))
    return TitleMenu.new(actions, Dialogs, media, startingCell)
end

return table.freeze(TitleScreen)
