local Signal = require('scripts.omw-v2.signal')

local UI = OpenMW.UI
local MorrowindUI = UI.Morrowind
local Services = OpenMW.Services
local InputActionService = Services.InputActionService
local InputSettings = Services.SettingsService.Input
local LocalizeEngine = Services.L10NService.GetContext('OMWEngine')
local LocalizeInterface = Services.L10NService.GetContext('Interface')
local Alignment = OpenMW.Enum.Alignment
local LayoutVector = UI.LayoutVector
local RowHeight = MorrowindUI.ListItem.GetHeight()

local Layout = require('scripts.omw-v2.ui.layout')
local GridTrack = UI.GridTrack

local function NavigateBindings(Rows, Index, Event)
    local Target
    if Event.ScanCodeName == 'Up' or Event.ButtonName == 'dpup' then
        Target = Rows[Index - 1]
    elseif Event.ScanCodeName == 'Down' or Event.ButtonName == 'dpdown' then
        Target = Rows[Index + 1]
    end
    if Target then Target:Focus() end
end

local function CreateButton(Name, Caption, Parent, Size)
    local Item = MorrowindUI.Button.new()
    Item.Root.Name = Name
    Item.Root.Size = Size
    Item.Root.Parent = Parent
    Item.Label.Text = Caption
    return Item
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

    local Columns = Layout.Grid(self.Root, {GridTrack.Fraction(.65), GridTrack.Fraction(.35)}, {GridTrack.Fraction(1)})
    local Main = Layout.Grid(Columns,
        {GridTrack.Fraction(1)},
        {GridTrack.Pixels(24), GridTrack.Pixels(8), GridTrack.Fraction(1), GridTrack.Pixels(8), GridTrack.Pixels(24)},
        UI.Insets.new(8, 6, 4, 10))
    Main.GridColumn = 1
    local Header = Layout.Grid(Main, {GridTrack.Fraction(.34), GridTrack.Fraction(.31)}, {GridTrack.Fraction(1)})
    Header.GridColumnGap = 6
    Header.GridRow = 1
    self.Switches = {
        KeyboardMouse = CreateButton('KeyboardMouseTab', LocalizeEngine('MouseAndKeyboard'), Header, LayoutVector.new(1, 0, 1, 0)),
        Controller = CreateButton('ControllerTab', LocalizeEngine('Controller'), Header, LayoutVector.new(1, 0, 1, 0)),
    }
    local List = MorrowindUI.Box.new()
    List.Name = 'Bindings'
    List.GridRow = 3
    List.Parent = Main
    self.View = MorrowindUI.ScrollPanel.new({WheelStep = RowHeight * 3})
    local ListBody = Layout.Cell(List, UI.Insets.new(4, 4, 4, 4))
    self.View.Root.Parent = ListBody

    self.Side = Layout.Grid(Columns, {GridTrack.Fraction(1)},
        {GridTrack.Pixels(24), GridTrack.Pixels(6), GridTrack.Pixels(24),
            GridTrack.Pixels(6), GridTrack.Pixels(24), GridTrack.Pixels(14),
            GridTrack.Pixels(22), GridTrack.Pixels(4), GridTrack.Pixels(18)},
        UI.Insets.new(4, 12, 8, 0))
    self.Side.GridColumn = 2

    self.Sets = {}

    self:CreateBindingLists()

    self.View.Content.Size = self.Sets[self.ActiveSet].Frame.Size
    InputActionService.BindingChanged:Connect(function(Id, Set) self:UpdateBinding(Id, Set) end, self.Root)

    for Set, Item in self.Switches do
        Item.SetSelected(Set == self.ActiveSet)
        Item.Activated:Connect(function()
            self:SelectBindingSet(Set)
        end)
    end
    local Reset = CreateButton('ResetBindings', LocalizeEngine('ResetControls'), Main, LayoutVector.new(1, 0, 0, 24))
    Reset.Root.GridRow = 5
    Reset.Activated:Connect(function()
        local Set = self.ActiveSet
        self.ConfirmationRequested:Fire(LocalizeEngine('ConfirmResetBindings'), Reset.Root, function()
            InputActionService:ResetBindings(Set)
            InputActionService:SaveBindings()
        end)
    end)
    self:CreateToggle('InvertXAxis', 'InvertXAxis', 1)
    self:CreateToggle('InvertYAxis', 'InvertYAxis', 3)
    self:CreateToggle('EnableController', 'EnableController', 5)
    local SensitivityLabel = MorrowindUI.Label.new(self.Side, LocalizeEngine('CameraSensitivity'), LayoutVector.new(1, 0, 0, 22))
    SensitivityLabel.TextAlignV = Alignment.Center
    SensitivityLabel.GridRow = 7
    local Sensitivity = MorrowindUI.Slider.new()
    Sensitivity.Root.Name = 'CameraSensitivity'
    Sensitivity.Root.GridRow = 9
    Sensitivity.Root.Parent = self.Side
    Sensitivity.Maximum, Sensitivity.Minimum, Sensitivity.Step = 5, .2, .01
    Sensitivity.Value = InputSettings.CameraSensitivity
    InputSettings:GetChangedSignal('CameraSensitivity'):Connect(function(Value) Sensitivity.Value = Value end, Sensitivity.Root)
    Sensitivity.ValueChanged:Connect(function(Value) InputSettings.CameraSensitivity = Value end)

    return {
        Root = self.Root,
        ConfirmationRequested = self.ConfirmationRequested.Event,
        CaptureStarted = self.CaptureStarted.Event,
        CaptureEnded = self.CaptureEnded.Event,
        Focus = function() self.Switches[self.ActiveSet].Root:Focus() end,
        CloseCapture = function() return self:CloseCapture() end,
    }
end

function ControlsSettings:BeginCapture(Id, Set, Control)
    if self.Capture then return end
    local Session = InputActionService:BeginRebind(Id, Set)
    self.Capture = Session
    self.CaptureStarted:Fire(Control)
    Session.Finished:Connect(function(Result)
        if self.Capture ~= Session then return end
        self.Capture = nil
        self.CaptureEnded:Fire()
        if Result == 'Applied' then InputActionService:SaveBindings() end
    end, self.Root)
end

function ControlsSettings:CloseCapture()
    if not self.Capture then return false end
    local Session = self.Capture
    self.Capture = nil
    Session:Cancel()
    self.CaptureEnded:Fire()
    return true
end

function ControlsSettings:UpdateBinding(Id, Set)
    local Item = self.Sets[Set].Buttons[Id]
    if not Item then return end
    local Binding = InputActionService:GetBinding(Id, Set)
    Item.Label.Text = if Binding then Binding.DisplayName else LocalizeInterface('None')
end

function ControlsSettings:CreateBindingLists()
    for _, Set in {'KeyboardMouse', 'Controller'} do
        local Entries = InputActionService:GetBindableActions(Set)
        local Frame = Layout.Column(self.View.Content)
        Frame.Name = Set .. 'Bindings'
        Frame.Size = LayoutVector.new(1, 0, 0, #Entries * RowHeight)
        Frame.Visible = Set == self.ActiveSet
        local Group = {Frame = Frame, Offset = 0, Buttons = {}, Rows = {}}
        self.Sets[Set] = Group
        for Index, Action in Entries do
            local Row = MorrowindUI.ListItem.new(Action.DisplayName)
            Row.Root.Name = Action.Id
            Row.Root.Size = LayoutVector.new(1, 0, 0, RowHeight)
            Row.Root.Parent = Frame
            Group.Buttons[Action.Id], Group.Rows[Index] = Row, Row.Root
            self:UpdateBinding(Action.Id, Set)
            self.View.RevealOnFocus(Row.Root)
            local function OnNavigate(Event)
                NavigateBindings(Group.Rows, Index, Event)
            end
            Row.Root.KeyDown:Connect(OnNavigate)
            Row.Root.KeyRepeated:Connect(OnNavigate)
            Row.Root.GamepadButtonDown:Connect(OnNavigate)
            Row.Activated:Connect(function() self:BeginCapture(Action.Id, Set, Row.Root) end)
        end
    end
end

function ControlsSettings:SelectBindingSet(Set)
    local _, Offset = self.View.GetPosition()
    self.Sets[self.ActiveSet].Offset = Offset
    self.ActiveSet = Set
    for Key, Other in self.Switches do
        Other.SetSelected(Key == Set)
        self.Sets[Key].Frame.Visible = Key == Set
    end
    self.View.Content.Size = self.Sets[Set].Frame.Size
    self.View.SetPosition(0, self.Sets[Set].Offset)
    if self.Sets[Set].Rows[1] then self.Sets[Set].Rows[1]:Focus() end
end

function ControlsSettings:CreateToggle(Name, Key, Index)
    local Fields = Layout.Grid(self.Side, {GridTrack.Pixels(46), GridTrack.Fraction(1)}, {GridTrack.Fraction(1)})
    Fields.GridRow = Index
    Fields.GridColumnGap = 6
    local Item = CreateButton(Name, '', Fields, LayoutVector.new(0, 46, 0, 24))
    local Caption = MorrowindUI.Label.new(Fields, LocalizeEngine(Key))
    Caption.TextAlignV = Alignment.Center
    local function UpdateToggleLabel(Value)
        Item.Label.Text = LocalizeInterface(if Value then 'On' else 'Off')
    end
    UpdateToggleLabel(InputSettings[Name])
    InputSettings:GetChangedSignal(Name):Connect(UpdateToggleLabel, Item.Root)
    Item.Activated:Connect(function() InputSettings[Name] = not InputSettings[Name] end)
end

return table.freeze({new = ControlsSettings.new})
