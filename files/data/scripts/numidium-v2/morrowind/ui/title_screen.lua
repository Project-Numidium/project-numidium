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

local TitleScreen = {}

function TitleScreen.new(startingCell)
    local actions = TitleActions.new(VFSService.FileExists(media.Credits))
    local title = TitleMenu.new(actions, Dialogs, media, startingCell)
    title.Version.TextColor = Numidium.UI.Morrowind.Constants.HeaderColor
    return title
end

return table.freeze(TitleScreen)
