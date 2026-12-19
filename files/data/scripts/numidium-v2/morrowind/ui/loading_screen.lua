local UI = Numidium.UI
local Alignment = Numidium.Enum.Alignment
local LayoutVector = UI.LayoutVector
local GridTrack = UI.GridTrack
local LoadingService = Numidium.Services.LoadingService
local FontService = Numidium.Services.FontService
local Layout = require('scripts.numidium-v2.ui.layout')
local Image = require('scripts.numidium-v2.morrowind.ui.components.image')

local fill = LayoutVector.new(1, 0, 1, 0)
local extensions = {tga = true, dds = true, ktx = true, png = true, bmp = true, jpeg = true, jpg = true}
local splashDuration = 5

local LoadingScreen = {}
LoadingScreen.__index = LoadingScreen

function LoadingScreen.new()
    local self = setmetatable({}, LoadingScreen)
    self.Splashes = {}

    for _, path in Numidium.Services.VFSService.ListFiles('splash/') do
        if extensions[path:match('%.([^./]+)$')] then
            table.insert(self.Splashes, path)
        end
    end

    return self
end

function LoadingScreen:Mount()
    LoadingService:UseLoadingLayer()
    Image.new(UI.Root, 'black', fill)

    self.Art = Layout.Cell(UI.Root)
    self.Art.ZIndex = 1
    self.Wallpaper = Image.new(self.Art, '', fill)
    self.Wallpaper.GridJustifySelf = Alignment.Center
    self.Wallpaper.GridAlignSelf = Alignment.Center

    self.Scene = Image.new(UI.Root, '', fill)
    self.Scene.ZIndex = 2

    self.Overlay = Layout.Cell(UI.Root)
    self.Overlay.ZIndex = 3

    self:CreateProgressPanel()

    LoadingService.ProgressChanged:Connect(function()
        self:UpdateProgress()
    end)

    LoadingService.LoadingFrame:Connect(function(elapsed)
        if self.Video then
            local state = self.Video.PlaybackState

            if state == 'Pending' or state == 'Playing' then
                self.Video.Stretch = LoadingService.StretchBackground
                return
            end

            self:FinishStartupVideo()
        end

        self:UpdateBackground(elapsed)
    end)

    LoadingService.LoadingFinished:Connect(function()
        self:FinishStartupVideo()
        self.Scene.Source = nil
        self.LastScene = nil
        self.WallpaperChangedAt = nil
    end)
end

function LoadingScreen:PlayStartupVideo(path)
    if not Numidium.Services.VFSService.FileExists(path) then
        print('Startup movie not found: ' .. path)
        return
    end

    self.Video = UI.VideoFrame.new()
    self.Video.Name = 'StartupVideo'
    self.Video.Size = fill
    self.Video.Source = path
    self.Video.ZIndex = 4
    self.Video.Parent = UI.Root

    self.Art.Visible = false
    self.Overlay.Visible = false

    Numidium.Services.UserInputService.KeyDown:Connect(function(event)
        if event.ScanCodeName == 'Escape' then
            self:FinishStartupVideo()
        end
    end, self.Video)

    LoadingService:WaitForStartupVideo(self.Video)
end

function LoadingScreen:FinishStartupVideo()
    if not self.Video then
        return
    end

    self.Video:Destroy()
    self.Video = nil
    self.Art.Visible = true
    self.Overlay.Visible = true
end

function LoadingScreen:CreateProgressPanel()
    local panel = UI.Morrowind.MessageBox.new(true)
    self.Panel = panel.Root
    self.Panel.GridJustifySelf = Alignment.Center
    self.Panel.Parent = self.Overlay

    local rows = {GridTrack.Pixels(18), GridTrack.Pixels(3), GridTrack.Pixels(6)}
    local fields = Layout.Grid(panel.Content, {GridTrack.Fraction(1)}, rows, UI.Insets.new(16, 5, 16, 0))

    self.Label = UI.Morrowind.Label.new(fields, '', fill)
    self.Label.TextAlignH = Alignment.Center
    self.Label.TextAlignV = Alignment.Center
    self.Label.TextColor = UI.Morrowind.Constants.TextColor

    local track = UI.Morrowind.Box.new(fields, fill)
    track.GridRow = 3

    local channel = UI.Frame.new()
    channel.Size = fill
    channel.Padding = UI.Insets.new(2, 2, 2, 2)
    channel.Parent = track

    self.Progress = Image.new(channel, 'white', fill)
    self.Progress.ColorTint = UI.Morrowind.Constants.ProgressBarColor
end

function LoadingScreen:UpdateProgress()
    local text = LoadingService.Label
    local file = LoadingService.FileName

    if file then
        text = if text == '' then file else text .. ' ' .. file
    end

    if self.Label.Text ~= text then
        self.Label.Text = text
        self.PanelWidth = math.max(300, FontService:MeasureText(text).X + 40)
    end

    self.Progress.Size = LayoutVector.new(LoadingService.Progress, 0, 1, 0)

    local centered = LoadingService.CenterPanel
    self.Overlay.Padding = UI.Insets.new(0, 0, 0, if centered then 0 else 8)
    self.Panel.GridAlignSelf = if centered then Alignment.Center else Alignment.End

    local scene = LoadingService.Background

    if self.LastScene ~= scene then
        self.LastScene = scene
        self.Scene.Source = scene
    end

    self.Scene.Visible = scene ~= nil
    self.Art.Visible = scene == nil and not self.Video
end

function LoadingScreen:UpdateBackground(elapsed)
    local width, height = UI.GetViewportSize()
    local panelWidth = math.min(width, self.PanelWidth or 300)

    if panelWidth ~= self.LastPanelWidth then
        self.Panel.Size = LayoutVector.new(0, panelWidth, 0, 48)
        self.LastPanelWidth = panelWidth
    end

    if self.Scene.Visible then
        return
    end

    if not self.WallpaperChangedAt or elapsed - self.WallpaperChangedAt >= splashDuration then
        self.WallpaperChangedAt = elapsed
        self.Wallpaper.Source = if #self.Splashes > 0 then self.Splashes[math.random(#self.Splashes)] else 'textures/numidium_loading_logo.png'
    end

    local stretch = LoadingService.StretchBackground

    if width == self.LastWidth and height == self.LastHeight and stretch == self.LastStretch then
        return
    end

    self.LastWidth, self.LastHeight, self.LastStretch = width, height, stretch

    if #self.Splashes == 0 then
        local size = math.floor(math.min(width, height) / 4)
        self.Wallpaper.Size = LayoutVector.new(0, size, 0, size)
    elseif stretch then
        self.Wallpaper.Size = fill
    else
        -- Morrowind splash art was authored for a 4:3 display.
        local fittedWidth = math.min(width, math.floor(height * 4 / 3))
        local fittedHeight = math.min(height, math.floor(width * 3 / 4))

        self.Wallpaper.Size = LayoutVector.new(0, fittedWidth, 0, fittedHeight)
    end
end

return table.freeze(LoadingScreen)
