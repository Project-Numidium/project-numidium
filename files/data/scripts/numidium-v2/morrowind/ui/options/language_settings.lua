local FontService = Numidium.Services.FontService

local Signal = require('scripts.numidium-v2.signal')

local UI = Numidium.UI
local MorrowindUI = UI.Morrowind
local Services = Numidium.Services
local languagePreferences = Services.SettingsService.Language
local LocalizeEngine = Services.L10NService.GetContext('NumidiumEngine')
local LocalizeInterface = Services.L10NService.GetContext('Interface')
local LayoutVector = UI.LayoutVector
local fill = LayoutVector.new(1, 0, 1, 0)
local rowHeight = 24
local Layout = require('scripts.numidium-v2.ui.layout')
local GridTrack = UI.GridTrack

local LanguageSettings = {}
LanguageSettings.__index = LanguageSettings

function LanguageSettings.new()
    local self = setmetatable({}, LanguageSettings)
    self.RestartRequested = Signal.new()

    self.Root = UI.Frame.new()
    self.Root.Name = 'LanguagePage'
    self.Root.Size = fill

    self.View = MorrowindUI.ScrollPanel.new()
    self.View.Root.Parent = self.Root

    self.Content = self.View.Content
    self.Content.FitHeightToContent = true

    local locales = Services.L10NService:GetAvailableLocales()
    local secondaryLocales = {{DisplayName = LocalizeInterface('None')}}

    for _, locale in locales do
        table.insert(secondaryLocales, locale)
    end

    local rows = Layout.Grid(self.Content, {GridTrack.Fraction(1)},
        {GridTrack.Pixels(22), GridTrack.Pixels(2), GridTrack.Pixels(48),
            GridTrack.Pixels(12), GridTrack.Pixels(24), GridTrack.Pixels(14),
            GridTrack.Auto(), GridTrack.Auto()},
        UI.Insets.new(8, 4, 8, 4))

    self.PrimaryHelp = self:CreateHelpLabel(rows, 'PrimaryLanguage', 7)
    self.SecondaryHelp = self:CreateHelpLabel(rows, 'SecondaryLanguage', 8)

    self.Dropdowns = MorrowindUI.Dropdown.new(self.Root, function(open) self:ShowHelp(not open) end)

    local note = MorrowindUI.Label.new()
    note.Name = 'LanguageNote'
    note.Text = LocalizeEngine('LanguageNote')
    note.Size = LayoutVector.new(1, 0, 0, 22)
    note.Parent = rows
    note.GridRow = 1

    self.Pickers = Layout.Grid(rows, {GridTrack.Fraction(1), GridTrack.Fraction(1)}, {GridTrack.Fraction(1)})
    self.Pickers.GridRow = 3
    self.Pickers.GridColumnGap = 8

    self.Primary = self:CreateLanguagePicker('PrimaryLanguage', locales, 1)
    self.Secondary = self:CreateLanguagePicker('SecondaryLanguage', secondaryLocales, 2)

    self.OverrideButton = MorrowindUI.Button.new()
    self.OverrideButton.Root.Name = 'GmstOverridesL10n'

    self.On, self.Off = LocalizeInterface('On'), LocalizeInterface('Off')

    local fontOptions = {Font = self.OverrideButton.Label.Font, TextSize = self.OverrideButton.Label.TextSize}
    local width = math.max(FontService:MeasureText(self.On, fontOptions).X, FontService:MeasureText(self.Off, fontOptions).X) + 16

    self.OverrideButton.Root.Size = LayoutVector.new(0, width, 0, rowHeight)

    local override = Layout.Row(rows, 6)
    override.GridRow = 5

    self.OverrideButton.Root.Parent = override

    self.View.RevealOnFocus(self.OverrideButton.Root)

    local overrideLabel = MorrowindUI.Label.new()
    overrideLabel.Name = 'GmstOverridesL10nLabel'
    overrideLabel.Text = LocalizeEngine('GmstOverridesL10n')
    overrideLabel.Size = LayoutVector.new(0, 0, 0, 22)
    overrideLabel.Parent = override
    overrideLabel.FlexAlignSelf = Numidium.Enum.Alignment.Start
    overrideLabel.FlexGrow = 1

    self:UpdateOverrideLabel(languagePreferences.GmstOverridesL10n)

    languagePreferences:GetChangedSignal('GmstOverridesL10n'):Connect(function(value)
        self:UpdateOverrideLabel(value)
    end, self.OverrideButton.Root)

    self.OverrideButton.Activated:Connect(function()
        languagePreferences.GmstOverridesL10n = not languagePreferences.GmstOverridesL10n
        self.RestartRequested:Fire(self.OverrideButton.Root)
    end)

    return {
        Root = self.Root,
        RestartRequested = self.RestartRequested.Event,
        Focus = function() self:Focus() end,
        ClosePicker = self.Dropdowns.Close,
    }
end

function LanguageSettings:Focus()
    local first = if self.Primary.Root.Enabled then self.Primary else self.Secondary
    first.Root:Focus()
end

function LanguageSettings:CreateHelpLabel(rows, name, row)
    local label = MorrowindUI.Label.new()
    label.Name = name .. 'Help'
    label.Text = LocalizeEngine(name .. 'Tooltip')
    label.TextAlignV = Numidium.Enum.Alignment.Start
    label.TextWrapped = true
    label.FitHeightToContent = true
    label.MinHeight = 22
    label.Size = LayoutVector.new(1, 0, 0, 0)
    label.GridRow = row
    label.Parent = rows

    return label
end

function LanguageSettings:ShowHelp(visible)
    self.PrimaryHelp.Visible = visible
    self.SecondaryHelp.Visible = visible
end

function LanguageSettings:CreateLanguagePicker(name, choices, column)
    local fields = Layout.Grid(self.Pickers,
        {GridTrack.Fraction(1)},
        {GridTrack.Pixels(20), GridTrack.Pixels(4), GridTrack.Pixels(rowHeight)})
    fields.GridColumn = column

    local label = MorrowindUI.Label.new()
    label.Name = name .. 'Label'
    label.Text = LocalizeEngine(name)
    label.Size = LayoutVector.new(1, 0, 0, 20)
    label.Parent = fields

    local entries = {}

    for index, choice in choices do
        entries[index] = {Name = choice.Code or 'None', Value = choice.Code, Label = choice.DisplayName}
    end

    local picker = self.Dropdowns.Add({
        Name = name, Parent = fields, Choices = entries, Size = LayoutVector.new(1, 0, 0, rowHeight),
        Select = function(value, trigger)
            languagePreferences[name] = value
            self.RestartRequested:Fire(trigger)
        end,
    })
    picker.Root.GridRow = 3

    local function UpdateSelection(value)
        picker.SetValue(value, value or LocalizeInterface('None'))
    end

    UpdateSelection(languagePreferences[name])
    languagePreferences:GetChangedSignal(name):Connect(UpdateSelection, picker.Root)
    self.View.RevealOnFocus(picker.Root)

    return picker
end

function LanguageSettings:UpdateOverrideLabel(value)
    self.OverrideButton.Label.Text = if value then self.On else self.Off
end

return table.freeze({new = LanguageSettings.new})
