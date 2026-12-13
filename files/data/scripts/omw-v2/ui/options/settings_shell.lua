local Text = require('scripts.omw-v2.ui.components.text')
local Signal = require('scripts.omw-v2.signal')

local UI = OpenMW.UI
local Services = OpenMW.Services
local FontService = Services.FontService
local SettingsService = Services.SettingsService
local Alignment = OpenMW.Enum.Alignment
local MorrowindUI = UI.Morrowind
local LayoutVector = UI.LayoutVector
local LocalizeEngine = Services.L10NService.GetContext('OMWEngine')
local LocalizeMenu = Services.L10NService.GetContext('LuaV2Title')
local LocalizeInterface = Services.L10NService.GetContext('Interface')
local Audio = require('scripts.omw-v2.ui.options.audio_settings')
local Preferences = require('scripts.omw-v2.ui.options.preferences_settings')
local Language = require('scripts.omw-v2.ui.options.language_settings')
local Video = require('scripts.omw-v2.ui.options.video_settings')
local Controls = require('scripts.omw-v2.ui.options.controls_settings')
local Scripts = require('scripts.omw-v2.ui.options.scripts_settings')
local Layout = require('scripts.omw-v2.ui.layout')
local GridTrack = UI.GridTrack
local Names = {'Preferences', 'Audio', 'Controls', 'Video', 'Scripts', 'Language'}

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

    local Shell = Layout.Grid(self.Content, {GridTrack.Fraction(1)},
        {GridTrack.Pixels(24), GridTrack.Pixels(6), GridTrack.Fraction(1), GridTrack.Pixels(8), GridTrack.Pixels(24)},
            UI.Insets.new(4, 8, 4, 6))
    local Header = Layout.Row(Shell, 5)
    Header.Name = 'Tabs'
    Header.GridRow = 1
    self.Tabs = {}
    for _, Name in Names do
        local Tab = MorrowindUI.Button.new({FitWidthToContent = true})
        Tab.Root.Name = Name
        Tab.Label.Text = LocalizeEngine(Name)
        Tab.Root.Size = LayoutVector.new(0, 0, 0, 24)
        Tab.Root.Parent = Header
        self.Tabs[Name] = Tab
    end

    local Panel = MorrowindUI.Box.new()
    Panel.Name = 'Page'
    Panel.GridRow = 3
    Panel.Parent = Shell
    local PageContent = Layout.Cell(Panel, UI.Insets.new(3, 3, 3, 3))

    self:CreateRestartNotice()
    self:CreateConfirmation()
    self:CreateCaptureNotice()

    self.Pages = {
        Preferences = Preferences.new(),
        Audio = Audio.new(),
        Controls = Controls.new(),
        Video = Video.new(),
        Scripts = Scripts.new(),
        Language = Language.new(),
    }
    self.Selected = 'Preferences'
    for _, Name in Names do
        self.Pages[Name].Root.Parent = PageContent
        self.Tabs[Name].Activated:Connect(function() self:SelectPage(Name) end)
    end

    for _, Page in {self.Pages.Controls, self.Pages.Video} do
        Page.ConfirmationRequested:Connect(function(Message, Control, OnAccept)
            self:OnConfirmationRequested(Message, Control, OnAccept)
        end)
    end
    self.Pages.Controls.CaptureStarted:Connect(function(Control) self:OnCaptureStarted(Control) end)
    self.Pages.Controls.CaptureEnded:Connect(self.CaptureNotice.Close)
    self.Pages.Language.RestartRequested:Connect(function(Control) self:OnRestartRequested(Control) end)

    self:SelectPage(self.Selected)

    local Footer = Layout.Row(Shell)
    Footer.Name = 'Footer'
    Footer.GridRow = 5
    Footer.FlexJustifyContent = OpenMW.Enum.Justification.End

    local Close = MorrowindUI.Button.new()
    Close.Root.Name = 'CloseButton'
    Close.Root.Size = LayoutVector.new(0, 48, 0, 24)
    Close.Label.Text = LocalizeInterface('OK')
    Close.Root.Parent = Footer

    Close.Activated:Connect(function() self:CloseWindow() end)

    return {
        Root = self.Root,
        Closed = self.Closed.Event,
        Open = function()
            self.Window.FitViewport()
            self.Root.Visible = true
            Services.MenuService.SetOptionsOpen(true)
            self.Pages[self.Selected].Focus()
        end,
        Close = function(RestoreFocus) return self:CloseWindow(RestoreFocus) end,
        Back = function()
            if self.Notice.Close() or self:CloseConfirmation() then return end
            local Page = self.Pages[self.Selected]
            if Page.CloseCapture and Page.CloseCapture() then return end
            if Page.ClosePicker and Page.ClosePicker(true) then return end
            self:CloseWindow()
        end,
        IsOpen = function() return self.Root.Visible end,
    }
end

function SettingsShell:OnRestartRequested(Control)
    self.Window.CancelDrag()
    self.Notice.Open(self.Dismiss.Root, Control)
end

function SettingsShell:CreateConfirmationButton(Name, Key)
    local Item = MorrowindUI.Button.new()
    Item.Root.Name = Name
    Item.Root.Size = LayoutVector.new(0, 96, 0, 24)
    Item.Root.Parent = self.ConfirmationActions
    Item.Label.Text = LocalizeInterface(Key)
    return Item
end

function SettingsShell:CloseConfirmation()
    self.OnAccept = nil
    return self.Confirm.Close()
end

function SettingsShell:OnConfirmationRequested(ChangeMessage, Control, Callback)
    local Available = math.min(self.Root.AbsoluteSize.X, 568) - 24
    Text.Wrap(self.Prompt, ChangeMessage, Available)
    self.OnAccept = Callback
    self.Cancel.Root.Visible = Callback ~= nil
    self.Window.CancelDrag()
    self.Confirm.Open(if Callback then self.Cancel.Root else self.Accept.Root, Control)
end

function SettingsShell:OnCaptureStarted(Control)
    self.Window.CancelDrag()
    self.CaptureNotice.Open(nil, Control)
end

function SettingsShell:SelectPage(Name)
    if self.Pages[self.Selected].CloseCapture then self.Pages[self.Selected].CloseCapture() end
    if self.Pages[self.Selected].ClosePicker then self.Pages[self.Selected].ClosePicker(false) end
    self.Selected = Name
    for PageName, Page in self.Pages do
        local Active = PageName == Name
        Page.Root.Visible = Active
        self.Tabs[PageName].SetSelected(Active)
    end
    if self.Root.Visible then self.Pages[Name].Focus() end
end

function SettingsShell:CloseWindow(RestoreFocus)
    self.Notice.Close()
    self:CloseConfirmation()
    if self.Pages[self.Selected].CloseCapture then self.Pages[self.Selected].CloseCapture() end
    if self.Pages[self.Selected].ClosePicker then self.Pages[self.Selected].ClosePicker(false) end
    self.Window.CancelDrag()
    self.Root.Visible = false
    Services.MenuService.SetOptionsOpen(false)
    self.Pages.Scripts.Save()
    SettingsService:Save()
    self.Closed:Fire(RestoreFocus ~= false)
end

function SettingsShell:CreateRestartNotice()
    local Message = MorrowindUI.Label.new()
    Message.Text = LocalizeEngine('ChangeRequiresRestart')
    Message.TextAlignH, Message.TextAlignV = Alignment.Center, Alignment.Center
    Message.Size = LayoutVector.new(1, -8, 0, 26)
    local MessageSize = FontService:MeasureText(Message.Text, {Font = Message.Font, TextSize = Message.TextSize})
    self.Notice = MorrowindUI.MessageModal.new(self.Root, {
        Width = math.max(260, MessageSize.X + 32), Height = 72, Background = self.Content,
    })
    self.Notice.Root.Name = 'RestartNotice'
    local NoticeBody = Layout.Grid(self.Notice.Content,
        {GridTrack.Fraction(1)},
        {GridTrack.Pixels(26), GridTrack.Fraction(1), GridTrack.Pixels(24)},
        UI.Insets.new(4, 4, 4, 4))
    Message.Parent = NoticeBody
    self.Dismiss = MorrowindUI.Button.new()
    self.Dismiss.Root.Name = 'RestartOK'
    self.Dismiss.Root.Size = LayoutVector.new(0, 64, 0, 24)
    self.Dismiss.Root.GridRow = 3
    self.Dismiss.Root.GridJustifySelf = Alignment.Center
    self.Dismiss.Root.Parent = NoticeBody
    self.Dismiss.Label.Text = LocalizeInterface('OK')
    self.Dismiss.Activated:Connect(self.Notice.Close)
end

function SettingsShell:CreateConfirmation()
    self.Confirm = MorrowindUI.MessageModal.new(self.Root, {Width = 568, Height = 96, Background = self.Content})
    self.Confirm.Root.Name = 'VideoConfirmation'
    self.Prompt = MorrowindUI.Label.new()
    self.Prompt.Size = LayoutVector.new(1, -16, 0, 53)
    self.Prompt.TextAlignH, self.Prompt.TextAlignV = Alignment.Center, Alignment.Center
    local ConfirmationBody = Layout.Grid(self.Confirm.Content,
        {GridTrack.Fraction(1)},
        {GridTrack.Pixels(53), GridTrack.Fraction(1), GridTrack.Pixels(24)},
        UI.Insets.new(8, 0, 8, 5))
    self.Prompt.Parent = ConfirmationBody
    self.ConfirmationActions = Layout.Row(ConfirmationBody, 10)
    self.ConfirmationActions.GridRow = 3
    self.ConfirmationActions.FlexJustifyContent = OpenMW.Enum.Justification.Center

    self.Accept = self:CreateConfirmationButton('VideoConfirmOK', 'OK')
    self.Cancel = self:CreateConfirmationButton('VideoConfirmCancel', 'Cancel')

    self.Accept.Activated:Connect(function()
        local Callback = self.OnAccept
        if self:CloseConfirmation() and Callback then Callback() end
    end)
    self.Cancel.Activated:Connect(function() self:CloseConfirmation() end)
end

function SettingsShell:CreateCaptureNotice()
    self.CaptureNotice = MorrowindUI.MessageModal.new(self.Root, {Width = 500, Height = 74, Background = self.Content})
    self.CaptureNotice.Root.Name = 'CaptureNotice'
    local CaptureText = MorrowindUI.Label.new()
    CaptureText.Size = LayoutVector.new(1, -12, 1, -12)
    CaptureText.TextAlignH, CaptureText.TextAlignV = Alignment.Center, Alignment.Center
    CaptureText.Text = LocalizeEngine('RebindAction') .. '\n' .. LocalizeMenu('CancelRebindHint')
    CaptureText.Parent = Layout.Cell(self.CaptureNotice.Content, UI.Insets.new(6, 6, 6, 6))
end

return table.freeze({new = SettingsShell.new})
