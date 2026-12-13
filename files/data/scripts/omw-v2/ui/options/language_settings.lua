local FontService = OpenMW.Services.FontService

local Text = require('scripts.omw-v2.ui.components.text')
local Signal = require('scripts.omw-v2.signal')

local UI = OpenMW.UI
local MorrowindUI = UI.Morrowind
local Services = OpenMW.Services
local LanguagePreferences = Services.SettingsService.Language
local LocalizeEngine = Services.L10NService.GetContext('OMWEngine')
local LocalizeInterface = Services.L10NService.GetContext('Interface')
local LayoutVector = UI.LayoutVector
local Fill = LayoutVector.new(1, 0, 1, 0)
local RowHeight = 24
local Layout = require('scripts.omw-v2.ui.layout')
local GridTrack = UI.GridTrack

local function WrapHelp(Widget, Message, Width)
    local Lines = Text.Wrap(Widget, Message, Width)
    local Height = Lines * 22
    Widget.Size = LayoutVector.new(1, 0, 0, Height)
    return Height
end

local LanguageSettings = {}
LanguageSettings.__index = LanguageSettings

function LanguageSettings.new()
    local self = setmetatable({}, LanguageSettings)
    self.RestartRequested = Signal.new()
    self.Root = UI.Frame.new()
    self.Root.Name = 'LanguagePage'
    self.Root.Size = Fill
    self.View = MorrowindUI.ScrollPanel.new()
    self.View.Root.Parent = self.Root
    self.Content = self.View.Content
    local Locales = Services.L10NService:GetAvailableLocales()
    local SecondaryLocales = {{DisplayName = LocalizeInterface('None')}}
    for _, Locale in Locales do table.insert(SecondaryLocales, Locale) end

    local Rows = Layout.Grid(self.Content, {GridTrack.Fraction(1)},
        {GridTrack.Pixels(22), GridTrack.Pixels(2), GridTrack.Pixels(48),
            GridTrack.Pixels(12), GridTrack.Pixels(24), GridTrack.Pixels(14),
            GridTrack.Auto(), GridTrack.Auto()},
        UI.Insets.new(8, 4, 8, 4))

    self.PrimaryHelp = MorrowindUI.Label.new()
    self.PrimaryHelp.Name = 'PrimaryLanguageHelp'
    self.PrimaryHelp.Size = LayoutVector.new(1, 0, 0, 22)
    self.PrimaryHelp.Parent = Rows
    self.PrimaryHelp.GridRow = 7

    self.SecondaryHelp = MorrowindUI.Label.new()
    self.SecondaryHelp.Name = 'SecondaryLanguageHelp'
    self.SecondaryHelp.Size = LayoutVector.new(1, 0, 0, 22)
    self.SecondaryHelp.Parent = Rows
    self.SecondaryHelp.GridRow = 8

    self.PrimaryHelp.TextAlignV = OpenMW.Enum.Alignment.Start
    self.SecondaryHelp.TextAlignV = OpenMW.Enum.Alignment.Start

    self.PrimaryHint, self.SecondaryHint = LocalizeEngine('PrimaryLanguageTooltip'), LocalizeEngine('SecondaryLanguageTooltip')
    Services.RunService.PreRender:Connect(function() self:UpdateHelpLayout() end, self.Root)

    self.Dropdowns = MorrowindUI.Dropdown.new(self.Root, function(Open) self:ShowHelp(not Open) end)

    local Note = MorrowindUI.Label.new()
    Note.Name = 'LanguageNote'
    Note.Text = LocalizeEngine('LanguageNote')
    Note.Size = LayoutVector.new(1, 0, 0, 22)
    Note.Parent = Rows
    Note.GridRow = 1
    self.Pickers = Layout.Grid(Rows, {GridTrack.Fraction(1), GridTrack.Fraction(1)}, {GridTrack.Fraction(1)})
    self.Pickers.GridRow = 3
    self.Pickers.GridColumnGap = 8

    local Primary = self:CreateLanguagePicker('PrimaryLanguage', Locales, 1)
    local Secondary = self:CreateLanguagePicker('SecondaryLanguage', SecondaryLocales, 2)
    self.OverrideButton = MorrowindUI.Button.new()
    self.OverrideButton.Root.Name = 'GmstOverridesL10n'
    self.On, self.Off = LocalizeInterface('On'), LocalizeInterface('Off')
    local FontOptions = {Font = self.OverrideButton.Label.Font, TextSize = self.OverrideButton.Label.TextSize}
    local Width = math.max(FontService:MeasureText(self.On, FontOptions).X, FontService:MeasureText(self.Off, FontOptions).X) + 16
    self.OverrideButton.Root.Size = LayoutVector.new(0, Width, 0, RowHeight)
    local Override = Layout.Row(Rows, 6)
    Override.GridRow = 5
    self.OverrideButton.Root.Parent = Override
    self.View.RevealOnFocus(self.OverrideButton.Root)

    local OverrideLabel = MorrowindUI.Label.new()
    OverrideLabel.Name = 'GmstOverridesL10nLabel'
    OverrideLabel.Text = LocalizeEngine('GmstOverridesL10n')
    OverrideLabel.Size = LayoutVector.new(0, 0, 0, 22)
    OverrideLabel.Parent = Override
    OverrideLabel.FlexAlignSelf = OpenMW.Enum.Alignment.Start
    OverrideLabel.FlexGrow = 1
    self:UpdateOverrideLabel(LanguagePreferences.GmstOverridesL10n)
    LanguagePreferences:GetChangedSignal('GmstOverridesL10n'):Connect(function(Value)
        self:UpdateOverrideLabel(Value)
    end, self.OverrideButton.Root)
    self.OverrideButton.Activated:Connect(function()
        LanguagePreferences.GmstOverridesL10n = not LanguagePreferences.GmstOverridesL10n
        self.RestartRequested:Fire(self.OverrideButton.Root)
    end)

    return {
        Root = self.Root,
        RestartRequested = self.RestartRequested.Event,
        Focus = function()
            local First = if Primary.Root.Enabled then Primary else Secondary
            First.Root:Focus()
        end,
        ClosePicker = self.Dropdowns.Close,
    }
end

function LanguageSettings:ShowHelp(Visible)
    self.PrimaryHelp.Visible = Visible
    self.SecondaryHelp.Visible = Visible
end

function LanguageSettings:UpdateHelpLayout()
    local Width = self.Content.AbsoluteSize.X - 16
    if not self.Root.Visible or Width <= 0 or self.PreviousWidth == Width then return end
    self.PreviousWidth = Width
    local PrimaryHeight = WrapHelp(self.PrimaryHelp, self.PrimaryHint, Width)
    local SecondaryHeight = WrapHelp(self.SecondaryHelp, self.SecondaryHint, Width)
    self.Content.Size = LayoutVector.new(1, 0, 0, 130 + PrimaryHeight + SecondaryHeight)
end

function LanguageSettings:CreateLanguagePicker(Name, Choices, Column)
    local Fields = Layout.Grid(self.Pickers,
        {GridTrack.Fraction(1)},
        {GridTrack.Pixels(20), GridTrack.Pixels(4), GridTrack.Pixels(RowHeight)})
    Fields.GridColumn = Column

    local Label = MorrowindUI.Label.new()
    Label.Name = Name .. 'Label'
    Label.Text = LocalizeEngine(Name)
    Label.Size = LayoutVector.new(1, 0, 0, 20)
    Label.Parent = Fields
    local Entries = {}
    for Index, Choice in Choices do
        Entries[Index] = {Name = Choice.Code or 'None', Value = Choice.Code, Label = Choice.DisplayName}
    end
    local Picker = self.Dropdowns.Add({
        Name = Name, Parent = Fields, Choices = Entries, Size = LayoutVector.new(1, 0, 0, RowHeight),
        Select = function(Value, Trigger)
            LanguagePreferences[Name] = Value
            self.RestartRequested:Fire(Trigger)
        end,
    })
    Picker.Root.GridRow = 3
    local function UpdateSelection(Value)
        Picker.SetValue(Value, Value or LocalizeInterface('None'))
    end
    UpdateSelection(LanguagePreferences[Name])
    LanguagePreferences:GetChangedSignal(Name):Connect(UpdateSelection, Picker.Root)
    self.View.RevealOnFocus(Picker.Root)
    return Picker
end

function LanguageSettings:UpdateOverrideLabel(Value)
    self.OverrideButton.Label.Text = if Value then self.On else self.Off
end

return table.freeze({new = LanguageSettings.new})
