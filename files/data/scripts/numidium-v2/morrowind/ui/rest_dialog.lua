local Services = Numidium.Services
local UI = Numidium.UI
local LayoutVector = UI.LayoutVector
local MorrowindUI = UI.Morrowind
local Layout = require('scripts.numidium-v2.ui.layout')
local Text = require('scripts.numidium-v2.ui.components.text')
local Signal = require('scripts.numidium-v2.signal')
local Image = require('scripts.numidium-v2.morrowind.ui.components.image')
local MessageStack = require('scripts.numidium-v2.morrowind.ui.message_stack')
local StatBar = require('scripts.numidium-v2.morrowind.ui.components.stat_bar')
local Controls = require('scripts.numidium-v2.morrowind.ui.inventory.controls')
local Calendar = Services.L10NService.GetContext('Calendar')
local Interface = Services.L10NService.GetContext('Interface')
local LocalizeEngine = Services.L10NService.GetContext('NumidiumEngine')
local Alignment = Numidium.Enum.Alignment

local RestDialog = {}
RestDialog.__index = RestDialog

local function GameString(key, fallback)
    return Services.L10NService:GetGameString(key, fallback)
end

local function FormatDate(date)
    local hour = math.floor(date.Hour)
    local clock = Calendar('timeFormat', {
        hour = hour,
        hour12 = (hour + 11) % 12 + 1,
        minute = math.floor(date.Hour % 1 * 60),
        period = Calendar(if hour < 12 then 'am' else 'pm'),
    })

    return string.format('%d %s (%s %d) %s', date.Day, Calendar('month' .. date.Month),
        Calendar('day'), date.DaysPassed, clock)
end

local function Description(mode)
    if mode == 'Rest' then
        return GameString('sRestMenu3', 'REST')
    elseif mode == 'Werewolf' then
        return GameString('sWerewolfRestMessage', 'Wait')
    end

    return GameString('sRestIllegal', "Resting here is illegal. You'll need to find a bed.")
end

function RestDialog.new()
    local self = setmetatable({}, RestDialog)
    self.Channel = Services.ReplicationService:GetEvent('Numidium.Rest')
    self.LevelUpRequested = Signal.new()

    return self
end

function RestDialog:Mount()
    self.Channel.OnClientEvent:Connect(function(...) self:OnResponse(...) end)

    Services.PlayerControlService.InputStep:Connect(function(state) self:OnInput(state) end)
    Services.UserInputService.KeyDown:Connect(function(event) self:OnKey(event) end)
    Services.UserInputService.GamepadButtonDown:Connect(function(event) self:OnGamepad(event) end)
    Services.RunService.PreRender:Connect(function(delta) self:UpdateFade(delta) end)
end

function RestDialog:OnInput(state)
    if not state.Private then
        return
    end

    if not self.RangeConnection then
        local settings = Services.SettingsService.Gameplay

        local function UpdateRange()
            self.Channel:FireServer('Range', 0, settings.ActorsProcessingRange)
        end

        self.RangeConnection = settings:GetChangedSignal('ActorsProcessingRange'):Connect(UpdateRange)
        UpdateRange()
    end

    if state.UiEnabled and state.Window == 'None' and not state.Dead and Services.InputActionService:WasPressed('Rest') then
        self:Request()
    end
end

function RestDialog:Request()
    if not self.Dialog and not Services.UIService:IsInputCaptured() and not Services.InteractionService:GetCurrent() then
        self.Channel:FireServer('Open')
    end
end

function RestDialog:OnResponse(action, revision, value, detail)
    if action == 'Open' then
        self:Open(revision, value, detail)
    elseif revision ~= self.Revision then
        return
    elseif action == 'Start' then
        self.TotalHours = value
        self:StartFade()
    elseif action == 'Progress' then
        self.Progress:SetValue(value, self.TotalHours)
    elseif action == 'Finish' then
        self.LevelUp = value

        if self.Shade then
            self.FinishedAt = detail
        else
            self:Close()
        end
    end
end

function RestDialog:Open(revision, mode, canHeal)
    self.Revision = revision
    self.Mode = mode
    self.CanHeal = canHeal

    local date = FormatDate(Services.TimeService:GetTime())
    local description = Description(mode)
    local label = MorrowindUI.Label.new()
    label.Text = description

    local width = math.max(276, Text.Measure(label).X + 26)
    label.Text = date
    width = math.max(width, Text.Measure(label).X + 26)

    local confirm = if mode == 'Rest' then GameString('sRest', 'Rest') else GameString('sWait', 'Wait')
    local cancel = Interface('Cancel')
    local heal = Interface('UntilHealed')
    local buttonWidth = 24

    for _, caption in {confirm, cancel, if canHeal then heal else nil} do
        label.Text = caption
        buttonWidth += Text.Measure(label).X + 24
    end

    label:Destroy()
    self.Dialog = MorrowindUI.MessageModal.new(UI.Root, {
        Width = math.max(width, buttonWidth), Height = 144, DimBackground = false, ZIndex = 58,
    })
    self.Dialog.Root.Name = 'RestDialog'

    local body = Layout.Column(self.Dialog.Content, 6, UI.Insets.new(8, 6, 8, 6))

    self.Date = Controls.CreateLabel(body, date)
    self.Description = Controls.CreateLabel(body, description)
    self.Amount = Controls.CreateLabel(body, '')

    self.Slider = MorrowindUI.Slider.new()
    self.Slider.Maximum = 24
    self.Slider.Minimum = 1
    self.Slider.Step = 1
    self.Slider.Value = 1
    self.Slider.Root.Size = LayoutVector.new(1, 0, 0, 18)
    self.Slider.Root.Parent = body

    self.Slider.ValueChanged:Connect(function(value) self:ShowHours(value) end)
    self:ShowHours(1)

    local buttons = Layout.Row(body, 6)
    buttons.Size = LayoutVector.new(1, 0, 0, 24)
    buttons.FlexJustifyContent = Numidium.Enum.Justification.End

    if canHeal then
        local untilHealed = Controls.CreateButton(buttons, heal)
        untilHealed.Activated:Connect(function() self:Submit('Heal') end)
    end

    self.Confirm = Controls.CreateButton(buttons, confirm)
    self.Cancel = Controls.CreateButton(buttons, cancel)

    self.Confirm.Activated:Connect(function() self:Submit('Start') end)
    self.Cancel.Activated:Connect(function() self:Submit('Cancel') end)
    self.Dialog.Open(self.Slider.Root)
end

function RestDialog:ShowHours(value)
    self.Amount.Text = value .. ' ' .. GameString('sRestMenu2', 'Hours')
end

function RestDialog:Submit(action)
    if not self.Dialog or self.Pending then
        return
    end

    self.Pending = true
    self.Channel:FireServer(action, self.Revision, self.Slider.Value)
end

function RestDialog:OnKey(event)
    if not self.Dialog or self.Pending then
        return
    end

    local key = event.ScanCodeName

    if key == 'Escape' then
        self:Submit('Cancel')
    elseif key == 'Return' and Services.UIService:GetFocusedWidget() == self.Slider.Root then
        self:Submit('Start')
    elseif key == 'Up' or key == 'Down' then
        self.Slider.Value = math.clamp(self.Slider.Value + (if key == 'Up' then 1 else -1), 1, 24)
        self:ShowHours(self.Slider.Value)
    end
end

function RestDialog:OnGamepad(event)
    if not self.Dialog or self.Pending then
        return
    end

    local button = event.ButtonName

    if button == 'b' then
        self:Submit('Cancel')
    elseif button == 'a' and Services.UIService:GetFocusedWidget() == self.Slider.Root then
        self:Submit('Start')
    elseif button == 'x' and self.CanHeal then
        self:Submit('Heal')
    elseif button == 'leftshoulder' or button == 'rightshoulder' then
        self.Slider.Value = if button == 'leftshoulder' then 1 else 24
        self:ShowHours(self.Slider.Value)
    end
end

function RestDialog:StartFade()
    local root = self.Dialog.Root
    self.Dialog.Panel.Visible = false

    self.Shade = Image.new(root, 'black', LayoutVector.new(1, 0, 1, 0))
    self.Shade.Opacity = 0
    self.Shade.ZIndex = 2

    local center = Layout.Cell(root)
    center.ZIndex = 3

    local panel = MorrowindUI.MessageBox.new(true, true)
    self.ProgressPanel = panel.Root
    self.ProgressPanel.Size = LayoutVector.new(0, 219, 0, 40)
    self.ProgressPanel.GridAlignSelf = Alignment.Center
    self.ProgressPanel.GridJustifySelf = Alignment.Center
    self.ProgressPanel.Visible = false
    self.ProgressPanel.Parent = center

    local track = Layout.Cell(panel.Content)
    self.Progress = StatBar.new(Numidium.Colors:FromHex('#35459f'), LayoutVector.new(0, 199, 0, 20))
    self.Progress.Root.GridAlignSelf = Alignment.Center
    self.Progress.Root.GridJustifySelf = Alignment.Center
    self.Progress.Root.Parent = track

    self.Progress:SetValue(0, self.TotalHours)

    local messages = MessageStack.Get()
    messages.Root:BringToFront()

    if Services.SettingsService.Gameplay.Autosave then
        messages:Show(LocalizeEngine('SavingInProgress'))
    end
end

function RestDialog:UpdateFade(delta)
    if not self.Shade then
        return
    end

    if self.FinishedAt and not self.FadingIn then
        -- Network events arrive after the scene update. Keep the cover for a
        -- complete scene frame after the final clock sample reaches this client.
        local date = Services.TimeService:GetTime()

        if date.DaysPassed * 24 + date.Hour < self.FinishedAt then
            return
        end

        self.FadingIn = true
        return
    end

    if self.FadingIn then
        self.ProgressPanel.Visible = false
        self.Shade.Opacity = math.max(0, self.Shade.Opacity - delta / 0.2)

        if self.Shade.Opacity == 0 then
            self:Close()
        end
    elseif not self.ProgressPanel.Visible then
        self.Shade.Opacity = math.min(1, self.Shade.Opacity + delta / 0.2)

        if self.Shade.Opacity == 1 then
            self.ProgressPanel.Visible = true
            self.Channel:FireServer('Covered', self.Revision)
        end
    end
end

function RestDialog:Close()
    self.Dialog.Close()
    self.Dialog.Root:Destroy()

    self.Dialog = nil
    self.Revision = nil
    self.Pending = false
    self.Shade = nil
    self.Progress = nil
    self.ProgressPanel = nil
    self.FinishedAt = nil
    self.FadingIn = false

    if self.LevelUp then
        self.LevelUpRequested:Fire()
        self.LevelUp = false
    end
end

return table.freeze(RestDialog)
