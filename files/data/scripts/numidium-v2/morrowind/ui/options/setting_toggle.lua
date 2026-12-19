local UI = Numidium.UI
local MorrowindUI = UI.Morrowind
local Services = Numidium.Services
local FontService = Services.FontService
local LocalizeEngine = Services.L10NService.GetContext('NumidiumEngine')
local LocalizeInterface = Services.L10NService.GetContext('Interface')
local Enum = Numidium.Enum
local Alignment = Enum.Alignment
local LayoutVector = UI.LayoutVector

local SettingToggle = {}

function SettingToggle.new(parent, definition)
    local group, name = definition.Group, definition.Name

    local row = UI.Flex.new()
    row.Name = name
    row.Size = LayoutVector.new(0, 0, 0, 24)
    row.FlexShrink = 0
    row.FlexGap = 6
    row.FlexAlignItems = Alignment.Center
    row.Parent = parent

    local button = MorrowindUI.Button.new()
    local on, off = LocalizeInterface('On'), LocalizeInterface('Off')
    local options = {Font = button.Label.Font, TextSize = button.Label.TextSize}
    local width = math.max(FontService:MeasureText(on, options).X, FontService:MeasureText(off, options).X)

    button.Root.Name = 'Toggle'
    button.Root.Size = LayoutVector.new(0, width + 16, 0, 24)
    button.Root.FlexShrink = 0
    button.Root.Parent = row

    local label = MorrowindUI.Label.new()
    label.Text = LocalizeEngine(definition.LabelKey)
    label.TextAlignV = Alignment.Center
    label.Size = LayoutVector.new(0, 0, 0, 22)
    label.FlexGrow = 1
    label.Parent = row

    local function UpdateToggle(value)
        button.Label.Text = if value then on else off
    end

    UpdateToggle(group[name])
    group:GetChangedSignal(name):Connect(UpdateToggle, row)
    button.Activated:Connect(function() group[name] = not group[name] end)

    return button
end

return table.freeze(SettingToggle)
