local UI = Numidium.UI
local LayoutVector = UI.LayoutVector
local MorrowindUI = UI.Morrowind
local Alignment = Numidium.Enum.Alignment
local L10NService = Numidium.Services.L10NService
local Layout = require('scripts.numidium-v2.ui.layout')

local SpellEffect = {}

local function FormatValue(unit, value)
    return if unit == 'TimesInt' then string.format('%.1f', value / 10) else tostring(value)
end

local function FormatMagnitude(effect)
    local unit = effect.MagnitudeUnit
    local minimum = effect.MinMagnitude
    local maximum = effect.MaxMagnitude

    if unit == 'None' or (minimum == 0 and maximum == 0) then
        return ''
    end

    local value = FormatValue(unit, minimum)
    local singular = minimum == maximum and math.abs(minimum) == 1

    if minimum ~= maximum then
        value ..= ' ' .. L10NService:GetGameString('sTo', 'to') .. ' ' .. FormatValue(unit, maximum)
    end

    local suffix

    if unit == 'TimesInt' then
        suffix = L10NService:GetGameString('sXTimesINT', 'x INT')
    elseif unit == 'Percentage' then
        suffix = L10NService:GetGameString('spercent', '%')
    elseif unit == 'Feet' then
        suffix = ' ' .. L10NService:GetGameString('sfeet', 'ft')
    elseif unit == 'Level' then
        suffix = ' ' .. L10NService:GetGameString(if singular then 'sLevel' else 'sLevels', 'levels')
    else
        suffix = ' ' .. L10NService:GetGameString(if singular then 'spoint' else 'spoints', 'pts')
    end

    return ' ' .. value .. suffix
end

function SpellEffect.Describe(effect, constant)
    local text = effect.Name .. FormatMagnitude(effect)

    if constant then
        return text
    end

    local duration = if effect.AppliedOnce then effect.Duration else math.max(1, effect.Duration)

    if duration > 0 and not effect.NoDuration then
        local seconds = L10NService:GetGameString(if duration == 1 then 'ssecond' else 'sseconds', 'secs')
        text ..= ' ' .. L10NService:GetGameString('sfor', 'for') .. ' ' .. duration .. ' ' .. seconds
    end

    if effect.Area > 0 then
        text ..= ' ' .. L10NService:GetGameString('sin', 'in') .. ' ' .. effect.Area
            .. ' ' .. L10NService:GetGameString('sfootarea', 'ft area')
    end

    if effect.NoTarget then
        return text
    end

    local range = L10NService:GetGameString('sRange' .. effect.Range, effect.Range)
    return text .. ' ' .. L10NService:GetGameString('sonword', 'on') .. ' ' .. range
end

function SpellEffect.CreateRow()
    local row = Layout.Row(nil, 4, UI.Insets.new(4, 0, 0, 0))
    row.Name = 'SpellEffect'
    row.Size = LayoutVector.new(1, 0, 0, 0)
    row.MinHeight = 24
    row.FitHeightToContent = true
    row.FlexAlignItems = Alignment.Center

    local icon = UI.ImageLabel.new()
    icon.Name = 'Icon'
    icon.Size = LayoutVector.new(0, 16, 0, 16)
    icon.Parent = row

    local label = MorrowindUI.Label.new()
    label.Name = 'Description'
    label.TextColor = MorrowindUI.Constants.TextColor
    label.TextAlignH = Alignment.Start
    label.TextAlignV = Alignment.Center
    label.TextWrapped = true
    label.FitHeightToContent = true
    label.Size = LayoutVector.new(1, -20, 0, 0)
    label.Parent = row

    return row, icon, label
end

function SpellEffect.new(effect, constant)
    local row, icon, label = SpellEffect.CreateRow()
    icon.Source = effect.Icon
    label.Text = SpellEffect.Describe(effect, constant)

    return row
end

return table.freeze(SpellEffect)
