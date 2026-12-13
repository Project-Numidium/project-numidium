local ui = OpenMW.UI
local theme = ui.Morrowind
local services = OpenMW.Services
local settings = services.SettingsService.Language
local text = services.L10NService.GetContext('OMWEngine')
local interface = services.L10NService.GetContext('Interface')
local layout = ui.LayoutVector.new
local fill = layout(1, 0, 1, 0)
local rowHeight = 24
local flow = require('scripts.omw-v2.ui.layout')
local pixels, fraction = ui.GridTrack.Pixels, ui.GridTrack.Fraction

local label = theme.Label.new

local function new(parent, confirmRestart)
    local root = ui.Frame.new()
    root.Name = 'LanguagePage'
    root.Size = fill
    root.Parent = parent
    local view = theme.ScrollPanel.new()
    view.Root.Parent = root
    local content = view.Content
    local locales = services.L10NService:GetAvailableLocales()
    local secondaryLocales = {{DisplayName = interface('None')}}
    for _, locale in locales do table.insert(secondaryLocales, locale) end

    local rows = flow.Grid(content, {fraction(1)},
        {pixels(22), pixels(2), pixels(48), pixels(12), pixels(24), pixels(14), ui.GridTrack.Auto(), ui.GridTrack.Auto()},
        ui.Insets.new(8, 4, 8, 4))
    local primaryHelp = label(rows, '', layout(1, 0, 0, 22), nil, 'PrimaryLanguageHelp')
    primaryHelp.GridRow = 7
    local secondaryHelp = label(rows, '', layout(1, 0, 0, 22), nil, 'SecondaryLanguageHelp')
    secondaryHelp.GridRow = 8
    local function showHelp(visible)
        primaryHelp.Visible = visible
        secondaryHelp.Visible = visible
    end

    local fonts = services.FontService
    local function wrapHelp(widget, message, width)
        local fontOptions = {Font = widget.Font, TextSize = widget.TextSize}
        local lines, line = {}, ''
        for word in message:gmatch('%S+') do
            local candidate = if line == '' then word else line .. ' ' .. word
            if line ~= '' and fonts:MeasureText(candidate, fontOptions).X > width then
                table.insert(lines, line)
                line = word
            else
                line = candidate
            end
        end
        table.insert(lines, line)
        widget.Text = table.concat(lines, '\n')
        local height = #lines * 22
        widget.Size = layout(1, 0, 0, height)
        return height
    end

    primaryHelp.TextAlignV = OpenMW.Enum.Alignment.Start
    secondaryHelp.TextAlignV = OpenMW.Enum.Alignment.Start
    local previousWidth
    local primaryHint, secondaryHint = text('PrimaryLanguageTooltip'), text('SecondaryLanguageTooltip')
    services.RunService.PreRender:Connect(function()
        local width = content.AbsoluteSize.X - 16
        if not root.Visible or width <= 0 or previousWidth == width then return end
        previousWidth = width
        local primaryHeight = wrapHelp(primaryHelp, primaryHint, width)
        local secondaryHeight = wrapHelp(secondaryHelp, secondaryHint, width)
        content.Size = layout(1, 0, 0, 130 + primaryHeight + secondaryHeight)
    end, root)

    local dropdowns = theme.Dropdown.new(root, function(open) showHelp(not open) end)
    local note = label(rows, text('LanguageNote'), layout(1, 0, 0, 22), nil, 'LanguageNote')
    note.GridRow = 1
    local pickers = flow.Grid(rows, {fraction(1), fraction(1)}, {fraction(1)})
    pickers.GridRow = 3
    pickers.GridColumnGap = 8

    local function addPicker(name, choices, column)
        local fields = flow.Grid(pickers, {fraction(1)}, {pixels(20), pixels(4), pixels(rowHeight)})
        fields.GridColumn = column
        label(fields, text(name), layout(1, 0, 0, 20), nil, name .. 'Label')
        local entries = {}
        for i, choice in choices do
            entries[i] = {Name = choice.Code or 'None', Value = choice.Code, Label = choice.DisplayName}
        end
        local picker = dropdowns.Add({
            Name = name, Parent = fields, Choices = entries, Size = layout(1, 0, 0, rowHeight),
            Select = function(value, trigger)
                settings[name] = value
                confirmRestart(trigger)
            end,
        })
        picker.Root.GridRow = 3
        local function update(value)
            picker.SetValue(value, value or interface('None'))
        end
        update(settings[name])
        settings:GetChangedSignal(name):Connect(update, picker.Root)
        view.RevealOnFocus(picker.Root)
        return picker
    end

    local primary = addPicker('PrimaryLanguage', locales, 1)
    local secondary = addPicker('SecondaryLanguage', secondaryLocales, 2)
    local gmst = theme.Button.new()
    gmst.Root.Name = 'GmstOverridesL10n'
    local on, off = interface('On'), interface('Off')
    local fontOptions = {Font = gmst.Label.Font, TextSize = gmst.Label.TextSize}
    local width = math.max(fonts:MeasureText(on, fontOptions).X, fonts:MeasureText(off, fontOptions).X) + 16
    gmst.Root.Size = layout(0, width, 0, rowHeight)
    local override = flow.Row(rows, 6)
    override.GridRow = 5
    gmst.Root.Parent = override
    view.RevealOnFocus(gmst.Root)
    local overrideLabel = label(override, text('GmstOverridesL10n'), layout(0, 0, 0, 22), nil, 'GmstOverridesL10nLabel')
    overrideLabel.FlexAlignSelf = OpenMW.Enum.Alignment.Start
    overrideLabel.FlexGrow = 1
    local function updateOverride(value)
        gmst.Label.Text = if value then on else off
    end
    updateOverride(settings.GmstOverridesL10n)
    settings:GetChangedSignal('GmstOverridesL10n'):Connect(updateOverride, gmst.Root)
    gmst.Activated:Connect(function()
        settings.GmstOverridesL10n = not settings.GmstOverridesL10n
        confirmRestart(gmst.Root)
    end)

    return {
        Root = root,
        Focus = function()
            local first = if primary.Root.Enabled then primary else secondary
            first.Root:Focus()
        end,
        ClosePicker = dropdowns.Close,
    }
end

return table.freeze({new = new})
