local ui = OpenMW.UI
local theme = ui.Morrowind
local services = OpenMW.Services
local settings = services.SettingsService
local fonts = services.FontService
local text = services.L10NService.GetContext('OMWEngine')
local interface = services.L10NService.GetContext('Interface')
local enum = OpenMW.Enum
local alignment = enum.Alignment
local layout = ui.LayoutVector.new
local flow = require('scripts.omw-v2.ui.layout')
local pixels, fraction = ui.GridTrack.Pixels, ui.GridTrack.Fraction
local sliderHeight, toggleHeight, gap, verticalPadding = 50, 24, 2, 4

local sliders = {
    {settings.Interface, 'MenuOpacity', 'MenuTransparency', 'TransparencyFull', 'TransparencyNone', 0, 1, .01},
    {settings.Interface, 'TooltipDelay', 'MenuHelpDelay', 'DelayLow', 'DelayHigh', 0, 1, .01},
    {settings.Gameplay, 'Difficulty', 'DifficultyValue', 'DifficultyEasy', 'DifficultyHard', -100, 100, 1, true},
    {settings.Gameplay, 'ActorsProcessingRange', 'ActorsProcessingRangeValue', 'DistanceLow', 'DistanceHigh',
        3584, 7168, 1, true},
}

local toggles = {
    {settings.Gameplay, 'Autosave', 'AutoSaveOnResting'},
    {settings.Gameplay, 'BestAttack', 'BestAttack'},
    {settings.Interface, 'Subtitles', 'Subtitles'},
    {settings.Interface, 'Crosshair', 'Crosshair'},
    {settings.Interface, 'MouseEmulationCursor', 'MouseEmulationCursor'},
}

local function addSlider(parent, definition)
    local group, name, labelKey, startKey, endKey, minimum, maximum, step, showValue = unpack(definition)
    local row = ui.Frame.new()
    row.Name = name
    row.Size = layout(0, 0, 0, sliderHeight)
    row.FlexShrink = 0
    row.Parent = parent

    local fields = flow.Grid(row, {fraction(1)}, {pixels(18), pixels(2), pixels(14), pixels(16)})
    local caption = theme.Label.new()
    caption.Size = layout(1, 0, 0, 18)
    caption.Parent = fields

    local slider = theme.Slider.new()
    slider.Root.Name = 'Slider'
    slider.Root.Size = layout(1, 0, 0, 14)
    slider.Root.GridRow = 3
    slider.Root.Parent = fields
    slider.Maximum, slider.Minimum, slider.Step = maximum, minimum, step

    local endpoints = flow.Grid(fields, {fraction(1), fraction(1)}, {fraction(1)})
    endpoints.GridRow = 4
    local function endpoint(key, align)
        local label = theme.Label.new()
        label.Text = text(key)
        label.TextAlignH = align
        label.Size = layout(1, 0, 0, 16)
        label.Parent = endpoints
    end
    endpoint(startKey, alignment.Start)
    endpoint(endKey, alignment.End)

    local function update(value)
        slider.Value = value
        caption.Text = if showValue then text(labelKey, {value = value}) else text(labelKey)
    end
    update(group[name])
    group:GetChangedSignal(name):Connect(update, row)
    slider.ValueChanged:Connect(function(value) group[name] = value end)
    return slider
end

local function addToggle(parent, definition)
    local group, name, labelKey = unpack(definition)
    local row = ui.Flex.new()
    row.Name = name
    row.Size = layout(0, 0, 0, toggleHeight)
    row.FlexShrink = 0
    row.FlexGap = 6
    row.FlexAlignItems = alignment.Center
    row.Parent = parent

    local button = theme.Button.new()
    local on, off = interface('On'), interface('Off')
    local options = {Font = button.Label.Font, TextSize = button.Label.TextSize}
    local width = math.max(fonts:MeasureText(on, options).X, fonts:MeasureText(off, options).X)
    button.Root.Name = 'Toggle'
    button.Root.Size = layout(0, width + 16, 0, 24)
    button.Root.FlexShrink = 0
    button.Root.Parent = row

    local label = theme.Label.new()
    label.Text = text(labelKey)
    label.TextAlignV = alignment.Center
    label.Size = layout(0, 0, 0, 22)
    label.FlexGrow = 1
    label.Parent = row

    local function update(value)
        button.Label.Text = if value then on else off
    end
    update(group[name])
    group:GetChangedSignal(name):Connect(update, row)
    button.Activated:Connect(function() group[name] = not group[name] end)
    return button.Root
end

local function new(parent)
    local view = theme.ScrollPanel.new()
    local root = view.Root
    root.Parent = parent
    local rows = ui.Flex.new()
    rows.Name = 'PreferencesRows'
    rows.Padding = ui.Insets.new(8, verticalPadding, 8, verticalPadding)
    rows.FlexDirection = enum.FlexDirection.Column
    rows.FlexAlignItems = alignment.Stretch
    rows.FlexGap = gap
    local height = #sliders * sliderHeight + #toggles * toggleHeight + (#sliders + #toggles - 1) * gap + 2 * verticalPadding
    view.Content.Size = layout(1, 0, 0, height)
    rows.Size = layout(1, 0, 1, 0)
    rows.Parent = view.Content

    local first
    for _, definition in sliders do
        local slider = addSlider(rows, definition)
        view.RevealOnFocus(slider.Root)
        first = first or slider
    end
    for _, definition in toggles do
        view.RevealOnFocus(addToggle(rows, definition))
    end
    return {Root = root, Focus = function() first:Focus() end}
end

return table.freeze({new = new})
