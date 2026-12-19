local Signal = require('scripts.numidium-v2.signal')

local UI = Numidium.UI
local MorrowindUI = UI.Morrowind
local Services = Numidium.Services
local InputActionService = Services.InputActionService
local inputSettings = Services.SettingsService.Input
local LocalizeEngine = Services.L10NService.GetContext('NumidiumEngine')
local LocalizeInterface = Services.L10NService.GetContext('Interface')
local Alignment = Numidium.Enum.Alignment
local LayoutVector = UI.LayoutVector
local rowHeight = MorrowindUI.ListItem.GetHeight()

local Layout = require('scripts.numidium-v2.ui.layout')
local GridTrack = UI.GridTrack

local function NavigateBindings(rows, index, event)
    local target

    if event.ScanCodeName == 'Up' or event.ButtonName == 'dpup' then
        target = rows[index - 1]
    elseif event.ScanCodeName == 'Down' or event.ButtonName == 'dpdown' then
        target = rows[index + 1]
    end

    if target then
        target:Focus()
    end
end

local function CreateButton(name, caption, parent, size)
    local item = MorrowindUI.Button.new()
    item.Root.Name = name
    item.Root.Size = size
    item.Root.Parent = parent
    item.Label.Text = caption

    return item
end

local ControlsSettings = {}
ControlsSettings.__index = ControlsSettings

function ControlsSettings.new()
    local self = setmetatable({}, ControlsSettings)
    self.ConfirmationRequested = Signal.new()
    self.CaptureStarted = Signal.new()
    self.CaptureEnded = Signal.new()

    self.Root = UI.Frame.new()
    self.Root.Name = 'ControlsPage'
    self.Root.Size = LayoutVector.new(1, 0, 1, 0)

    self.ActiveSet = 'KeyboardMouse'

    local columns = Layout.Grid(self.Root, {GridTrack.Fraction(.65), GridTrack.Fraction(.35)}, {GridTrack.Fraction(1)})

    local main = Layout.Grid(columns,
        {GridTrack.Fraction(1)},
        {GridTrack.Pixels(24), GridTrack.Pixels(8), GridTrack.Fraction(1), GridTrack.Pixels(8), GridTrack.Pixels(24)},
        UI.Insets.new(8, 6, 4, 10))
    main.GridColumn = 1

    local header = Layout.Grid(main, {GridTrack.Fraction(.34), GridTrack.Fraction(.31)}, {GridTrack.Fraction(1)})
    header.GridColumnGap = 6
    header.GridRow = 1

    self.Switches = {
        KeyboardMouse = CreateButton('KeyboardMouseTab', LocalizeEngine('MouseAndKeyboard'), header, LayoutVector.new(1, 0, 1, 0)),
        Controller = CreateButton('ControllerTab', LocalizeEngine('Controller'), header, LayoutVector.new(1, 0, 1, 0)),
    }

    local list = MorrowindUI.Box.new()
    list.Name = 'Bindings'
    list.GridRow = 3
    list.Parent = main

    self.View = MorrowindUI.ScrollPanel.new({WheelStep = rowHeight * 3})

    local listBody = Layout.Cell(list, UI.Insets.new(4, 4, 4, 4))
    self.View.Root.Parent = listBody

    self.Side = Layout.Grid(columns, {GridTrack.Fraction(1)},
        {GridTrack.Pixels(24), GridTrack.Pixels(6), GridTrack.Pixels(24),
            GridTrack.Pixels(6), GridTrack.Pixels(24), GridTrack.Pixels(14),
            GridTrack.Pixels(22), GridTrack.Pixels(4), GridTrack.Pixels(18)},
        UI.Insets.new(4, 12, 8, 0))
    self.Side.GridColumn = 2

    self.Sets = {}

    self:CreateBindingLists()

    self.View.Content.Size = self.Sets[self.ActiveSet].Frame.Size

    InputActionService.BindingChanged:Connect(function(id, set) self:UpdateBinding(id, set) end, self.Root)

    for set, item in self.Switches do
        item.SetSelected(set == self.ActiveSet)

        item.Activated:Connect(function()
            self:SelectBindingSet(set)
        end)
    end

    local reset = CreateButton('ResetBindings', LocalizeEngine('ResetControls'), main, LayoutVector.new(1, 0, 0, 24))
    reset.Root.GridRow = 5

    reset.Activated:Connect(function()
        local set = self.ActiveSet
        self.ConfirmationRequested:Fire(LocalizeEngine('ConfirmResetBindings'), reset.Root, function()
            InputActionService:ResetBindings(set)
            InputActionService:SaveBindings()
        end)
    end)

    self:CreateToggle('InvertXAxis', 'InvertXAxis', 1)
    self:CreateToggle('InvertYAxis', 'InvertYAxis', 3)
    self:CreateToggle('EnableController', 'EnableController', 5)

    local sensitivityLabel = MorrowindUI.Label.new(self.Side, LocalizeEngine('CameraSensitivity'), LayoutVector.new(1, 0, 0, 22))
    sensitivityLabel.TextAlignV = Alignment.Center
    sensitivityLabel.GridRow = 7

    local sensitivity = MorrowindUI.Slider.new()
    sensitivity.Root.Name = 'CameraSensitivity'
    sensitivity.Root.GridRow = 9
    sensitivity.Root.Parent = self.Side
    sensitivity.Maximum, sensitivity.Minimum, sensitivity.Step = 5, .2, .01
    sensitivity.Value = inputSettings.CameraSensitivity

    inputSettings:GetChangedSignal('CameraSensitivity'):Connect(function(value) sensitivity.Value = value end, sensitivity.Root)
    sensitivity.ValueChanged:Connect(function(value) inputSettings.CameraSensitivity = value end)

    return {
        Root = self.Root,
        ConfirmationRequested = self.ConfirmationRequested.Event,
        CaptureStarted = self.CaptureStarted.Event,
        CaptureEnded = self.CaptureEnded.Event,
        Focus = function() self.Switches[self.ActiveSet].Root:Focus() end,
        CloseCapture = function() return self:CloseCapture() end,
    }
end

function ControlsSettings:BeginCapture(id, set, control)
    if self.Capture then
        return
    end

    local session = InputActionService:BeginRebind(id, set)
    self.Capture = session

    self.CaptureStarted:Fire(control)

    session.Finished:Connect(function(result) self:OnCaptureFinished(session, result) end, self.Root)
end

function ControlsSettings:OnCaptureFinished(session, result)
    if self.Capture ~= session then
        return
    end

    self.Capture = nil
    self.CaptureEnded:Fire()

    if result == 'Applied' then
        InputActionService:SaveBindings()
    end
end

function ControlsSettings:CloseCapture()
    if not self.Capture then
        return false
    end

    local session = self.Capture
    self.Capture = nil

    session:Cancel()
    self.CaptureEnded:Fire()

    return true
end

function ControlsSettings:UpdateBinding(id, set)
    local item = self.Sets[set].Buttons[id]

    if not item then
        return
    end

    local binding = InputActionService:GetBinding(id, set)

    item.Label.Text = if binding then binding.DisplayName else LocalizeInterface('None')
end

function ControlsSettings:CreateBindingLists()
    for _, set in {'KeyboardMouse', 'Controller'} do
        local entries = InputActionService:GetBindableActions(set)

        local frame = Layout.Column(self.View.Content)
        frame.Name = set .. 'Bindings'
        frame.Size = LayoutVector.new(1, 0, 0, #entries * rowHeight)
        frame.Visible = set == self.ActiveSet

        local group = {Frame = frame, Offset = 0, Buttons = {}, Rows = {}}
        self.Sets[set] = group

        for index, action in entries do
            local row = MorrowindUI.ListItem.new(action.DisplayName)
            row.Root.Name = action.Id
            row.Root.Size = LayoutVector.new(1, 0, 0, rowHeight)
            row.Root.Parent = frame

            group.Buttons[action.Id], group.Rows[index] = row, row.Root

            self:UpdateBinding(action.Id, set)
            self.View.RevealOnFocus(row.Root)

            local function OnNavigate(event)
                NavigateBindings(group.Rows, index, event)
            end
            row.Root.KeyDown:Connect(OnNavigate)
            row.Root.KeyRepeated:Connect(OnNavigate)
            row.Root.GamepadButtonDown:Connect(OnNavigate)
            row.Activated:Connect(function() self:BeginCapture(action.Id, set, row.Root) end)
        end
    end
end

function ControlsSettings:SelectBindingSet(set)
    local _, offset = self.View.GetPosition()
    self.Sets[self.ActiveSet].Offset = offset
    self.ActiveSet = set

    for key, other in self.Switches do
        other.SetSelected(key == set)
        self.Sets[key].Frame.Visible = key == set
    end

    self.View.Content.Size = self.Sets[set].Frame.Size
    self.View.SetPosition(0, self.Sets[set].Offset)

    if self.Sets[set].Rows[1] then
        self.Sets[set].Rows[1]:Focus()
    end
end

function ControlsSettings:CreateToggle(name, key, index)
    local fields = Layout.Grid(self.Side, {GridTrack.Pixels(46), GridTrack.Fraction(1)}, {GridTrack.Fraction(1)})
    fields.GridRow = index
    fields.GridColumnGap = 6

    local item = CreateButton(name, '', fields, LayoutVector.new(0, 46, 0, 24))

    local caption = MorrowindUI.Label.new(fields, LocalizeEngine(key))
    caption.TextAlignV = Alignment.Center

    local function UpdateToggleLabel(value)
        item.Label.Text = LocalizeInterface(if value then 'On' else 'Off')
    end

    UpdateToggleLabel(inputSettings[name])
    inputSettings:GetChangedSignal(name):Connect(UpdateToggleLabel, item.Root)
    item.Activated:Connect(function() inputSettings[name] = not inputSettings[name] end)
end

return table.freeze({new = ControlsSettings.new})
