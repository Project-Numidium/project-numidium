local UI = OpenMW.UI
local MorrowindUI = UI.Morrowind
local Services = OpenMW.Services
local SettingsService = Services.SettingsService
local FontService = Services.FontService
local LocalizeEngine = Services.L10NService.GetContext('OMWEngine')
local LocalizeInterface = Services.L10NService.GetContext('Interface')
local Enum = OpenMW.Enum
local Alignment = Enum.Alignment
local LayoutVector = UI.LayoutVector
local Layout = require('scripts.omw-v2.ui.layout')
local GridTrack = UI.GridTrack
local SliderHeight, ToggleHeight, Gap, VerticalPadding = 50, 24, 2, 4

local Sliders = {
    {
        Group = SettingsService.Interface, Name = 'MenuOpacity', LabelKey = 'MenuTransparency',
        StartKey = 'TransparencyFull', EndKey = 'TransparencyNone',
        Minimum = 0, Maximum = 1, Step = .01,
    },
    {
        Group = SettingsService.Interface, Name = 'TooltipDelay', LabelKey = 'MenuHelpDelay',
        StartKey = 'DelayLow', EndKey = 'DelayHigh',
        Minimum = 0, Maximum = 1, Step = .01,
    },
    {
        Group = SettingsService.Gameplay, Name = 'Difficulty', LabelKey = 'DifficultyValue',
        StartKey = 'DifficultyEasy', EndKey = 'DifficultyHard',
        Minimum = -100, Maximum = 100, Step = 1, ShowValue = true,
    },
    {
        Group = SettingsService.Gameplay, Name = 'ActorsProcessingRange', LabelKey = 'ActorsProcessingRangeValue',
        StartKey = 'DistanceLow', EndKey = 'DistanceHigh',
        Minimum = 3584, Maximum = 7168, Step = 1, ShowValue = true,
    },
}

local Toggles = {
    {Group = SettingsService.Gameplay, Name = 'Autosave', LabelKey = 'AutoSaveOnResting'},
    {Group = SettingsService.Gameplay, Name = 'BestAttack', LabelKey = 'BestAttack'},
    {Group = SettingsService.Interface, Name = 'Subtitles', LabelKey = 'Subtitles'},
    {Group = SettingsService.Interface, Name = 'Crosshair', LabelKey = 'Crosshair'},
    {Group = SettingsService.Interface, Name = 'MouseEmulationCursor', LabelKey = 'MouseEmulationCursor'},
}

local function CreateEndpointLabel(Endpoints, Key, Align)
    local Label = MorrowindUI.Label.new()
    Label.Text = LocalizeEngine(Key)
    Label.TextAlignH = Align
    Label.Size = LayoutVector.new(1, 0, 0, 16)
    Label.Parent = Endpoints
end

local function CreateSliderRow(Parent, Definition)
    local Group, Name = Definition.Group, Definition.Name
    local Row = UI.Frame.new()
    Row.Name = Name
    Row.Size = LayoutVector.new(0, 0, 0, SliderHeight)
    Row.FlexShrink = 0
    Row.Parent = Parent

    local Fields = Layout.Grid(Row,
        {GridTrack.Fraction(1)},
        {GridTrack.Pixels(18), GridTrack.Pixels(2), GridTrack.Pixels(14), GridTrack.Pixels(16)})
    local Caption = MorrowindUI.Label.new()
    Caption.Size = LayoutVector.new(1, 0, 0, 18)
    Caption.Parent = Fields

    local Slider = MorrowindUI.Slider.new()
    Slider.Root.Name = 'Slider'
    Slider.Root.Size = LayoutVector.new(1, 0, 0, 14)
    Slider.Root.GridRow = 3
    Slider.Root.Parent = Fields
    Slider.Maximum, Slider.Minimum, Slider.Step = Definition.Maximum, Definition.Minimum, Definition.Step

    local Endpoints = Layout.Grid(Fields, {GridTrack.Fraction(1), GridTrack.Fraction(1)}, {GridTrack.Fraction(1)})
    Endpoints.GridRow = 4
    CreateEndpointLabel(Endpoints, Definition.StartKey, Alignment.Start)
    CreateEndpointLabel(Endpoints, Definition.EndKey, Alignment.End)

    local function UpdateSlider(Value)
        Slider.Value = Value
        Caption.Text = if Definition.ShowValue then LocalizeEngine(Definition.LabelKey, {value = Value}) else LocalizeEngine(Definition.LabelKey)
    end
    UpdateSlider(Group[Name])
    Group:GetChangedSignal(Name):Connect(UpdateSlider, Row)
    Slider.ValueChanged:Connect(function(Value) Group[Name] = Value end)
    return Slider
end

local function CreateToggleRow(Parent, Definition)
    local Group, Name = Definition.Group, Definition.Name
    local Row = UI.Flex.new()
    Row.Name = Name
    Row.Size = LayoutVector.new(0, 0, 0, ToggleHeight)
    Row.FlexShrink = 0
    Row.FlexGap = 6
    Row.FlexAlignItems = Alignment.Center
    Row.Parent = Parent

    local Button = MorrowindUI.Button.new()
    local On, Off = LocalizeInterface('On'), LocalizeInterface('Off')
    local Options = {Font = Button.Label.Font, TextSize = Button.Label.TextSize}
    local Width = math.max(FontService:MeasureText(On, Options).X, FontService:MeasureText(Off, Options).X)
    Button.Root.Name = 'Toggle'
    Button.Root.Size = LayoutVector.new(0, Width + 16, 0, 24)
    Button.Root.FlexShrink = 0
    Button.Root.Parent = Row

    local Label = MorrowindUI.Label.new()
    Label.Text = LocalizeEngine(Definition.LabelKey)
    Label.TextAlignV = Alignment.Center
    Label.Size = LayoutVector.new(0, 0, 0, 22)
    Label.FlexGrow = 1
    Label.Parent = Row

    local function UpdateToggle(Value)
        Button.Label.Text = if Value then On else Off
    end
    UpdateToggle(Group[Name])
    Group:GetChangedSignal(Name):Connect(UpdateToggle, Row)
    Button.Activated:Connect(function() Group[Name] = not Group[Name] end)
    return Button.Root
end

local function new()
    local View = MorrowindUI.ScrollPanel.new()
    local Root = View.Root
    local Rows = UI.Flex.new()
    Rows.Name = 'PreferencesRows'
    Rows.Padding = UI.Insets.new(8, VerticalPadding, 8, VerticalPadding)
    Rows.FlexDirection = Enum.FlexDirection.Column
    Rows.FlexAlignItems = Alignment.Stretch
    Rows.FlexGap = Gap
    local Height = #Sliders * SliderHeight + #Toggles * ToggleHeight + (#Sliders + #Toggles - 1) * Gap + 2 * VerticalPadding
    View.Content.Size = LayoutVector.new(1, 0, 0, Height)
    Rows.Size = LayoutVector.new(1, 0, 1, 0)
    Rows.Parent = View.Content

    local FirstSlider
    for _, Definition in Sliders do
        local Slider = CreateSliderRow(Rows, Definition)
        View.RevealOnFocus(Slider.Root)
        FirstSlider = FirstSlider or Slider
    end
    for _, Definition in Toggles do
        View.RevealOnFocus(CreateToggleRow(Rows, Definition))
    end
    return {Root = Root, Focus = function() FirstSlider:Focus() end}
end

return table.freeze({new = new})
