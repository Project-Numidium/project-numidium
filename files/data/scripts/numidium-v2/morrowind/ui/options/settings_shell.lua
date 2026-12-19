local Signal = require('scripts.numidium-v2.signal')

local UI = Numidium.UI
local Services = Numidium.Services
local FontService = Services.FontService
local SettingsService = Services.SettingsService
local Alignment = Numidium.Enum.Alignment
local MorrowindUI = UI.Morrowind
local LayoutVector = UI.LayoutVector
local LocalizeEngine = Services.L10NService.GetContext('NumidiumEngine')
local LocalizeMenu = Services.L10NService.GetContext('LuaV2Title')
local LocalizeInterface = Services.L10NService.GetContext('Interface')
local Gameplay = require('scripts.numidium-v2.morrowind.ui.options.gameplay_settings')
local Audio = require('scripts.numidium-v2.morrowind.ui.options.audio_settings')
local Preferences = require('scripts.numidium-v2.morrowind.ui.options.preferences_settings')
local Language = require('scripts.numidium-v2.morrowind.ui.options.language_settings')
local Video = require('scripts.numidium-v2.morrowind.ui.options.video_settings')
local Controls = require('scripts.numidium-v2.morrowind.ui.options.controls_settings')
local Scripts = require('scripts.numidium-v2.morrowind.ui.options.scripts_settings')
local Layout = require('scripts.numidium-v2.ui.layout')
local GridTrack = UI.GridTrack
local names = {'Preferences', 'Gameplay', 'Audio', 'Controls', 'Video', 'Scripts', 'Language'}

local SettingsShell = {}
SettingsShell.__index = SettingsShell

function SettingsShell.new()
    local self = setmetatable({}, SettingsShell)
    self.Closed = Signal.new()

    self.Window = MorrowindUI.TitledWindow.new(LocalizeMenu('SettingsCaption'), {
        InitialWidth = 800, InitialHeight = 400, MinimumWidth = 640, MinimumHeight = 400, ViewportMargin = 12,
    })

    self.Root = self.Window.Root
    self.Root.Name = 'Settings'
    self.Root.Visible = false
    self.Root.ZIndex = 4

    self.Content = self.Root:FindFirstDescendantByName('InnerContent')

    local shell = Layout.Grid(self.Content, {GridTrack.Fraction(1)},
        {GridTrack.Pixels(24), GridTrack.Pixels(6), GridTrack.Fraction(1), GridTrack.Pixels(8), GridTrack.Pixels(24)},
        UI.Insets.new(4, 8, 4, 6))

    local header = Layout.Row(shell, 5)
    header.Name = 'Tabs'
    header.GridRow = 1

    self.Tabs = {}

    for _, name in names do
        local tab = MorrowindUI.Button.new({FitWidthToContent = true})
        tab.Root.Name = name
        tab.Label.Text = LocalizeEngine(name)
        tab.Root.Size = LayoutVector.new(0, 0, 0, 24)
        tab.Root.Parent = header

        self.Tabs[name] = tab
    end

    local panel = MorrowindUI.Box.new()
    panel.Name = 'Page'
    panel.GridRow = 3
    panel.Parent = shell

    local pageContent = Layout.Cell(panel, UI.Insets.new(3, 3, 3, 3))

    self:CreateRestartNotice()
    self:CreateConfirmation()
    self:CreateCaptureNotice()

    self.Pages = {
        Preferences = Preferences.new(),
        Gameplay = Gameplay.new(),
        Audio = Audio.new(),
        Controls = Controls.new(),
        Video = Video.new(),
        Scripts = Scripts.new(),
        Language = Language.new(),
    }

    self.Selected = 'Preferences'

    for _, name in names do
        self.Pages[name].Root.Parent = pageContent
        self.Tabs[name].Activated:Connect(function() self:SelectPage(name) end)
    end

    for _, page in {self.Pages.Controls, self.Pages.Video} do
        page.ConfirmationRequested:Connect(function(message, control, onAccept)
            self:OnConfirmationRequested(message, control, onAccept)
        end)
    end

    self.Pages.Controls.CaptureStarted:Connect(function(control) self:OnCaptureStarted(control) end)
    self.Pages.Controls.CaptureEnded:Connect(self.CaptureNotice.Close)
    self.Pages.Language.RestartRequested:Connect(function(control) self:OnRestartRequested(control) end)

    self:SelectPage(self.Selected)

    local footer = Layout.Row(shell)
    footer.Name = 'Footer'
    footer.GridRow = 5
    footer.FlexJustifyContent = Numidium.Enum.Justification.End

    local close = MorrowindUI.Button.new()
    close.Root.Name = 'CloseButton'
    close.Root.Size = LayoutVector.new(0, 48, 0, 24)
    close.Label.Text = LocalizeInterface('OK')
    close.Root.Parent = footer

    close.Activated:Connect(function() self:CloseWindow() end)

    return {
        Root = self.Root,
        Closed = self.Closed.Event,
        Open = function() self:Open() end,
        Close = function(restoreFocus) return self:CloseWindow(restoreFocus) end,
        Back = function() self:Back() end,
        IsOpen = function() return self.Root.Visible end,
    }
end

function SettingsShell:Open()
    if self.InputCapture then
        return
    end

    self.Window.FitViewport()
    self.Root.Visible = true
    self.InputCapture = Services.UIService:CaptureInput(self.Root)
    self.Pages[self.Selected].Focus()
end

function SettingsShell:Back()
    if self.Notice.Close() or self:CloseConfirmation() then
        return
    end

    local page = self.Pages[self.Selected]

    if page.CloseCapture and page.CloseCapture() then
        return
    end

    if page.ClosePicker and page.ClosePicker(true) then
        return
    end

    self:CloseWindow()
end

function SettingsShell:OnRestartRequested(control)
    self.Window.CancelDrag()
    self.Notice.Open(self.Dismiss.Root, control)
end

function SettingsShell:CreateConfirmationButton(name, key)
    local item = MorrowindUI.Button.new()
    item.Root.Name = name
    item.Root.Size = LayoutVector.new(0, 96, 0, 24)
    item.Root.Parent = self.ConfirmationActions
    item.Label.Text = LocalizeInterface(key)

    return item
end

function SettingsShell:CloseConfirmation()
    self.OnAccept = nil
    return self.Confirm.Close()
end

function SettingsShell:OnConfirmationRequested(changeMessage, control, callback)
    self.Prompt.Text = changeMessage

    self.OnAccept = callback
    self.Cancel.Root.Visible = callback ~= nil

    self.Window.CancelDrag()

    local initialFocus = if callback then self.Cancel.Root else self.Accept.Root

    self.Confirm.Open(initialFocus, control)
end

function SettingsShell:OnCaptureStarted(control)
    self.Window.CancelDrag()
    self.CaptureNotice.Open(nil, control)
end

function SettingsShell:SelectPage(name)
    if self.Pages[self.Selected].CloseCapture then
        self.Pages[self.Selected].CloseCapture()
    end

    if self.Pages[self.Selected].ClosePicker then
        self.Pages[self.Selected].ClosePicker(false)
    end

    self.Selected = name

    for pageName, page in self.Pages do
        local active = pageName == name
        page.Root.Visible = active
        self.Tabs[pageName].SetSelected(active)
    end

    if self.Root.Visible then
        self.Pages[name].Focus()
    end
end

function SettingsShell:CloseWindow(restoreFocus)
    self.Notice.Close()
    self:CloseConfirmation()

    if self.Pages[self.Selected].CloseCapture then
        self.Pages[self.Selected].CloseCapture()
    end

    if self.Pages[self.Selected].ClosePicker then
        self.Pages[self.Selected].ClosePicker(false)
    end

    self.Window.CancelDrag()
    self.Root.Visible = false
    if self.InputCapture then
        self.InputCapture:Release()
        self.InputCapture = nil
    end

    self.Pages.Scripts.Save()
    SettingsService:Save()
    self.Closed:Fire(restoreFocus ~= false)
end

function SettingsShell:CreateRestartNotice()
    local message = MorrowindUI.Label.new()
    message.Text = LocalizeEngine('ChangeRequiresRestart')
    message.TextAlignH, message.TextAlignV = Alignment.Center, Alignment.Center
    message.Size = LayoutVector.new(1, -8, 0, 26)

    local messageSize = FontService:MeasureText(message.Text, {Font = message.Font, TextSize = message.TextSize})

    self.Notice = MorrowindUI.MessageModal.new(self.Root, {
        Width = math.max(260, messageSize.X + 32), Height = 72, Background = self.Content,
    })
    self.Notice.Root.Name = 'RestartNotice'

    local noticeBody = Layout.Grid(self.Notice.Content,
        {GridTrack.Fraction(1)},
        {GridTrack.Pixels(26), GridTrack.Fraction(1), GridTrack.Pixels(24)},
        UI.Insets.new(4, 4, 4, 4))

    message.Parent = noticeBody

    self.Dismiss = MorrowindUI.Button.new()
    self.Dismiss.Root.Name = 'RestartOK'
    self.Dismiss.Root.Size = LayoutVector.new(0, 64, 0, 24)
    self.Dismiss.Root.GridRow = 3
    self.Dismiss.Root.GridJustifySelf = Alignment.Center
    self.Dismiss.Root.Parent = noticeBody
    self.Dismiss.Label.Text = LocalizeInterface('OK')

    self.Dismiss.Activated:Connect(self.Notice.Close)
end

function SettingsShell:CreateConfirmation()
    self.Confirm = MorrowindUI.MessageModal.new(self.Root, {Width = 568, Height = 96, Background = self.Content})
    self.Confirm.Root.Name = 'VideoConfirmation'

    self.Prompt = MorrowindUI.Label.new()
    self.Prompt.TextWrapped = true
    self.Prompt.Size = LayoutVector.new(1, 0, 0, 53)
    self.Prompt.TextAlignH, self.Prompt.TextAlignV = Alignment.Center, Alignment.Center

    local confirmationBody = Layout.Grid(self.Confirm.Content,
        {GridTrack.Fraction(1)},
        {GridTrack.Pixels(53), GridTrack.Fraction(1), GridTrack.Pixels(24)},
        UI.Insets.new(8, 0, 8, 5))

    self.Prompt.Parent = confirmationBody

    self.ConfirmationActions = Layout.Row(confirmationBody, 10)
    self.ConfirmationActions.GridRow = 3
    self.ConfirmationActions.FlexJustifyContent = Numidium.Enum.Justification.Center

    self.Accept = self:CreateConfirmationButton('VideoConfirmOK', 'OK')
    self.Cancel = self:CreateConfirmationButton('VideoConfirmCancel', 'Cancel')

    self.Accept.Activated:Connect(function()
        local callback = self.OnAccept

        if self:CloseConfirmation() and callback then
            callback()
        end
    end)
    self.Cancel.Activated:Connect(function() self:CloseConfirmation() end)
end

function SettingsShell:CreateCaptureNotice()
    self.CaptureNotice = MorrowindUI.MessageModal.new(self.Root, {Width = 500, Height = 74, Background = self.Content})
    self.CaptureNotice.Root.Name = 'CaptureNotice'

    local captureText = MorrowindUI.Label.new()
    captureText.Size = LayoutVector.new(1, -12, 1, -12)
    captureText.TextAlignH, captureText.TextAlignV = Alignment.Center, Alignment.Center
    captureText.Text = LocalizeEngine('RebindAction') .. '\n' .. LocalizeMenu('CancelRebindHint')
    captureText.Parent = Layout.Cell(self.CaptureNotice.Content, UI.Insets.new(6, 6, 6, 6))
end

return table.freeze({new = SettingsShell.new})
