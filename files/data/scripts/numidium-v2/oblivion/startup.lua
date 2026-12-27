local Services = Numidium.Services
local UI = Numidium.UI
local LayoutVector = UI.LayoutVector
local Startup = {}

local movies = table.freeze({
    'video/bethesda softworks HD720p.bik',
    'video/2k games.bik',
    'video/game studios.bik',
    'video/Oblivion Legal.bik',
})

function Startup.StartLoading()
    local Loading = Services.LoadingService
    Loading:UseLoadingLayer()

    local Theme = require('scripts.numidium-v2.oblivion.ui.theme')
    local background = UI.ImageLabel.new()
    background.Size = LayoutVector.new(1, 0, 1, 0)
    background.Source = Theme.Background
    background.Parent = UI.Root

    if Loading.SkipMenu then
        return
    end

    local VideoSequence = require('scripts.numidium-v2.ui.video_sequence')
    local video = UI.VideoFrame.new()
    video.Name = 'StartupVideo'
    video.Size = background.Size
    video.ZIndex = 1
    video.Parent = UI.Root

    background.Source = 'black'

    local sequence = VideoSequence.new(video, movies, function()
        video:Destroy()
        background.Source = Theme.Background
    end)
    sequence:Play()

    if sequence.Playing then
        Loading.LoadingFrame:Connect(function() sequence:Update() end, video)
        Loading:WaitForStartupVideo(video)
    end
end

function Startup.Initialize()
    local Theme = require('scripts.numidium-v2.oblivion.ui.theme')
    Theme.Initialize()

    if Services.NetworkService then
        local Session = require('scripts.numidium-v2.oblivion.session')
        Services.NetworkService:SetStartingCell(Session.StartingCell)
    end
end

function Startup.StartTitle()
    local TitleScreen = require('scripts.numidium-v2.oblivion.ui.title_screen')
    local title = TitleScreen.new()

    title:Mount()

    -- Bind the New action once the game supplies movement, pause and return controls.
    if Startup.StartControls and Services.NetworkService then
        title:BindSession(Services.NetworkService)
    end

    return title
end

return table.freeze(Startup)
