local VFSService = OpenMW.Services.VFSService
local TitleMenu = require('scripts.omw-v2.ui.title_menu')
local TitleActions = require('scripts.omw-v2.morrowind.ui.title_actions')
local Dialogs = require('scripts.omw-v2.morrowind.ui.dialogs')

local media = table.freeze({
    LogoSetting = 'Movies_Morrowind_Logo',
    Logo = 'video/mw_logo.bik',
    Intro = 'video/mw_intro.bik',
    Background = 'video/menu_background.bik',
    Artwork = 'textures/menu_morrowind.dds',
    Music = 'music/special/morrowind title.mp3',
    Credits = 'video/mw_credits.bik',
})

local TitleScreen = {}

function TitleScreen.new()
    local actions = TitleActions.new(VFSService.FileExists(media.Credits))
    return TitleMenu.new(actions, Dialogs, media)
end

return table.freeze(TitleScreen)
