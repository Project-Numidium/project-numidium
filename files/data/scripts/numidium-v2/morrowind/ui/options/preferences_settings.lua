local UI = Numidium.UI
local MorrowindUI = UI.Morrowind
local Services = Numidium.Services
local SettingsService = Services.SettingsService
local SettingToggle = require('scripts.numidium-v2.morrowind.ui.options.setting_toggle')
local LocalizeEngine = Services.L10NService.GetContext('NumidiumEngine')
local Enum = Numidium.Enum
local Alignment = Enum.Alignment
local LayoutVector = UI.LayoutVector
local Layout = require('scripts.numidium-v2.ui.layout')
local GridTrack = UI.GridTrack
local sliderHeight, toggleHeight, gap, verticalPadding = 50, 24, 2, 4

local sliders = {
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

local toggles = {
    {Group = SettingsService.Gameplay, Name = 'Autosave', LabelKey = 'AutoSaveOnResting'},
    {Group = SettingsService.Gameplay, Name = 'BestAttack', LabelKey = 'BestAttack'},
    {Group = SettingsService.Interface, Name = 'Subtitles', LabelKey = 'Subtitles'},
    {Group = SettingsService.Interface, Name = 'Crosshair', LabelKey = 'Crosshair'},
    {Group = SettingsService.Interface, Name = 'MouseEmulationCursor', LabelKey = 'MouseEmulationCursor'},
}

local PreferencesSettings = {}
PreferencesSettings.__index = PreferencesSettings

function PreferencesSettings.new()
    local self = setmetatable({}, PreferencesSettings)
    self.View = MorrowindUI.ScrollPanel.new()

    self.Rows = UI.Flex.new()
    self.Rows.Name = 'PreferencesRows'
    self.Rows.Padding = UI.Insets.new(8, verticalPadding, 8, verticalPadding)
    self.Rows.FlexDirection = Enum.FlexDirection.Column
    self.Rows.FlexAlignItems = Alignment.Stretch
    self.Rows.FlexGap = gap

    local spacing = (#sliders + #toggles - 1) * gap + 2 * verticalPadding
    local height = #sliders * sliderHeight + #toggles * toggleHeight + spacing

    self.View.Content.Size = LayoutVector.new(1, 0, 0, height)

    self.Rows.Size = LayoutVector.new(1, 0, 1, 0)
    self.Rows.Parent = self.View.Content

    for _, definition in sliders do
        local slider = self:CreateSliderRow(definition)
        self.FirstSlider = self.FirstSlider or slider
    end

    for _, definition in toggles do
        local button = SettingToggle.new(self.Rows, definition)
        self.View.RevealOnFocus(button.Root)
    end

    return {
        Root = self.View.Root,
        Focus = function() self:Focus() end,
    }
end

function PreferencesSettings:Focus()
    self.FirstSlider:Focus()
end

local function CreateEndpointLabel(endpoints, key, align)
    local label = MorrowindUI.Label.new()
    label.Text = LocalizeEngine(key)
    label.TextAlignH = align
    label.Size = LayoutVector.new(1, 0, 0, 16)
    label.Parent = endpoints
end

function PreferencesSettings:CreateSliderRow(definition)
    local group, name = definition.Group, definition.Name

    local row = UI.Frame.new()
    row.Name = name
    row.Size = LayoutVector.new(0, 0, 0, sliderHeight)
    row.FlexShrink = 0
    row.Parent = self.Rows

    local fields = Layout.Grid(row,
        {GridTrack.Fraction(1)},
        {GridTrack.Pixels(18), GridTrack.Pixels(2), GridTrack.Pixels(14), GridTrack.Pixels(16)})

    local caption = MorrowindUI.Label.new()
    caption.Size = LayoutVector.new(1, 0, 0, 18)
    caption.Parent = fields

    local slider = MorrowindUI.Slider.new()
    slider.Root.Name = 'Slider'
    slider.Root.Size = LayoutVector.new(1, 0, 0, 14)
    slider.Root.GridRow = 3
    slider.Root.Parent = fields
    slider.Maximum, slider.Minimum, slider.Step = definition.Maximum, definition.Minimum, definition.Step

    local endpoints = Layout.Grid(fields, {GridTrack.Fraction(1), GridTrack.Fraction(1)}, {GridTrack.Fraction(1)})
    endpoints.GridRow = 4

    CreateEndpointLabel(endpoints, definition.StartKey, Alignment.Start)
    CreateEndpointLabel(endpoints, definition.EndKey, Alignment.End)

    local function UpdateSlider(value)
        slider.Value = value

        caption.Text = if definition.ShowValue then LocalizeEngine(definition.LabelKey, {value = value}) else LocalizeEngine(definition.LabelKey)
    end

    UpdateSlider(group[name])
    group:GetChangedSignal(name):Connect(UpdateSlider, row)
    slider.ValueChanged:Connect(function(value) group[name] = value end)

    self.View.RevealOnFocus(slider.Root)
    return slider
end

return table.freeze({new = PreferencesSettings.new})
