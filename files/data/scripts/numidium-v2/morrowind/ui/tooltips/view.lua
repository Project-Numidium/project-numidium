local UI = Numidium.UI
local LayoutVector = UI.LayoutVector
local Alignment = Numidium.Enum.Alignment
local Services = Numidium.Services
local FontService = Services.FontService
local Layout = require('scripts.numidium-v2.ui.layout')
local Image = require('scripts.numidium-v2.morrowind.ui.components.image')
local Textures = require('scripts.numidium-v2.morrowind.ui.components.textures')
local StatBar = require('scripts.numidium-v2.morrowind.ui.components.stat_bar')
local SpellEffect = require('scripts.numidium-v2.morrowind.ui.spell_effect')
local Description = require('scripts.numidium-v2.morrowind.ui.tooltips.description')
local Debug = require('scripts.numidium-v2.morrowind.ui.tooltips.debug')
local Item = require('scripts.numidium-v2.morrowind.ui.tooltips.item')
local Magic = require('scripts.numidium-v2.morrowind.ui.tooltips.magic')

local normal = Numidium.Colors:FromHex('#000000')
local owned = Numidium.Colors:FromHex('#260000')
local titleColor = UI.Morrowind.Constants.HeaderColor
local chargeColor = Numidium.Colors:FromHex('#c83c1e')
local chargeLabel = Services.L10NService:GetGameString('sCharges', 'Charge:')

local View = {}
View.__index = View

function View.new(tooltip)
    local self = setmetatable({}, View)
    self.Tooltip = tooltip
    self.Tooltip.Background.Source = 'white'

    return self
end

local function GetSkills()
    local player = Services.PlayerService.LocalPlayer
    local actor = player and player.IsValid and player.Actor
    local morrowind = actor and actor.Morrowind

    return morrowind and morrowind.Stats.Skills
end

local function Measure(description)
    local titleWidth = FontService:MeasureText(description.Title).X
    local width = titleWidth + (if description.Icon then 38 else 0)
    local effects = {}

    for _, line in description.Lines do
        width = math.max(width, FontService:MeasureText(line).X)
    end

    for index, effect in description.Effects do
        if not effect.Unknown then
            local text = SpellEffect.Describe(effect, description.Constant)
            effects[index] = text
            width = math.max(width, 24 + FontService:MeasureText(text).X)
        end
    end

    if description.Charge then
        width = math.max(width, 140 + FontService:MeasureText(chargeLabel).X)
    end

    return math.min(width + 16, 500, UI.Root.AbsoluteSize.X - 4), titleWidth, effects
end

local function CreateLabel(parent, text, width)
    local label = UI.Morrowind.Label.new(parent, text, LayoutVector.new(0, width, 0, 0))
    label.TextAlignH = Alignment.Center
    label.TextAlignV = Alignment.Center
    label.TextColor = UI.Morrowind.Constants.TextColor
    label.TextWrapped = true
    label.MinHeight = 16
    label.FitHeightToContent = true

    return label
end

local function CreateRow(parent, height)
    local row = Layout.Row(parent, 6)
    row.FlexJustifyContent = Numidium.Enum.Justification.Center
    row.FlexAlignItems = Alignment.Center
    row.Size = LayoutVector.new(1, 0, 0, 0)
    row.MinHeight = height
    row.FitHeightToContent = true

    return row
end

local function CreateSection(parent, padding)
    local section = Layout.Column(parent, 0, padding)
    section.Size = LayoutVector.new(1, 0, 0, 0)
    section.FitHeightToContent = true
    return section
end

function View:CreateBody()
    self.Body = CreateSection(self.Tooltip.Content, UI.Insets.new(6, 4, 6, 4))
    self.Header = CreateRow(self.Body, 20)
    self.Icon = Image.new(self.Header, nil, LayoutVector.new(0, 32, 0, 32))
    self.Title = CreateLabel(self.Header, '', 0)
    self.Title.TextColor = titleColor
    self.Title.MinHeight = 20

    -- Separate sections keep new rows before the charge bar as the pools grow.
    self.Lines = CreateSection(self.Body)
    self.Effects = CreateSection(self.Body)
    self.Labels = {}
    self.EffectRows = {}
end

function View:UpdateCharge(description)
    if not self.ChargeRow and description.Charge then
        self.ChargeRow = CreateRow(self.Body, 24)
        self.Bar = StatBar.new(chargeColor)
        CreateLabel(self.ChargeRow, chargeLabel, FontService:MeasureText(chargeLabel).X + 2)
        self.Bar.Root.Parent = self.ChargeRow
    end

    if self.ChargeRow then
        self.ChargeRow.Visible = description.Charge ~= nil
        if description.Charge then
            self.Bar:SetValue(description.Charge, description.MaxCharge)
        end
    end
end

function View:UpdateLines(lines, width)
    self.Lines.Visible = #lines > 0
    for index, text in lines do
        local label = self.Labels[index]

        if not label then
            label = CreateLabel(self.Lines, text, width)
            self.Labels[index] = label
        else
            label.Text = text
            label.Size = LayoutVector.new(0, width, 0, 0)
            label.Visible = true
        end
    end

    for index = #lines + 1, #self.Labels do
        self.Labels[index].Visible = false
    end
end

function View:UpdateEffects(effects, captions)
    self.Effects.Visible = #effects > 0
    for index, effect in effects do
        local row = self.EffectRows[index]

        if not row then
            local root, icon, label = SpellEffect.CreateRow()
            root.Parent = self.Effects
            row = {Root = root, Icon = icon, Label = label}
            self.EffectRows[index] = row
        end

        row.Root.Visible = true
        row.Root.MinHeight = if effect.Unknown then 16 else 24
        row.Root.Padding = UI.Insets.new(if effect.Unknown then 0 else 4, 0, 0, 0)
        row.Icon.Visible = not effect.Unknown
        row.Icon.Source = effect.Icon
        row.Label.Text = captions[index] or '?'
        row.Label.TextAlignH = if effect.Unknown then Alignment.Center else Alignment.Start
        row.Label.Size = LayoutVector.new(1, if effect.Unknown then 0 else -20, 0, 0)
    end

    for index = #effects + 1, #self.EffectRows do
        self.EffectRows[index].Root.Visible = false
    end
end

function View:Render(description, highlight)
    if self.VitalRow then
        self.VitalRow.Visible = false
        if self.Body then
            self.Body.Visible = true
        end
    end

    if not self.Body then
        self:CreateBody()
    end

    local width, titleWidth, effects = Measure(description)
    local labelWidth = if description.Icon then math.min(width - 50, titleWidth + 2) else width - 12

    self.Tooltip.Background.ColorTint = if highlight then owned else normal
    self.Body.Size = LayoutVector.new(0, width, 0, 0)
    self.Header.MinHeight = if description.Icon then 32 else 20
    self.Icon.Visible = description.Icon ~= nil
    self.Icon.Source = description.Icon
    self.Title.Text = description.Title
    self.Title.Size = LayoutVector.new(0, labelWidth, 0, 0)

    self:UpdateLines(description.Lines, width - 12)
    self:UpdateEffects(description.Effects, effects)
    self:UpdateCharge(description)
    self.Tooltip.Root.Size = LayoutVector.new(0, width + 4, 0, self.Body.AbsoluteSize.Y + 4)
end

function View:RenderVital(stat, bar)
    if self.Body then
        self.Body.Visible = false
    end

    if not self.VitalRow then
        self.VitalRow = Layout.Row(self.Tooltip.Content, 8, UI.Insets.new(12, 12, 12, 12))
        self.VitalRow.FlexAlignItems = Alignment.Start
        self.VitalRow.FitHeightToContent = true
        self.VitalIcon = Image.new(self.VitalRow, nil, LayoutVector.new(0, 32, 0, 32))
        self.VitalText = CreateLabel(self.VitalRow, '', 0)
        self.VitalText.Name = 'VitalDescription'
        self.VitalText.TextAlignH = Alignment.Start
    end

    local description = Services.L10NService:GetGameString(stat.Help, stat.Id)
    local text = description .. '\n' .. bar.Current .. ' / ' .. bar.Maximum
    local width = math.min(392, UI.Root.AbsoluteSize.X - 68, FontService:MeasureText(text).X + 2)

    self.Tooltip.Background.ColorTint = normal
    self.VitalRow.Visible = true
    self.VitalRow.Size = LayoutVector.new(0, width + 64, 0, 0)
    self.VitalIcon.Source = Textures.StatIcons[stat.Id]
    self.VitalText.Size = LayoutVector.new(0, width, 0, 0)
    self.VitalText.Text = text
    self.Tooltip.Root.Size = LayoutVector.new(0, width + 68, 0, self.VitalRow.AbsoluteSize.Y + 4)
end

function View:RenderItem(item, world, highlight)
    local description = Item.Describe(item, GetSkills(), world)

    if Services.UIService:IsFullHelpEnabled() then
        Debug.Append(description, item)
    end

    self:Render(description, highlight)
end

function View:RenderSpell(spell, showCost)
    self:Render(Magic.DescribeSpell(spell, GetSkills(), showCost))
end

function View:RenderTarget(focus, highlight)
    local description = Description.new(focus.Name)

    if focus:IsA('Door') or focus:IsA('Container') then
        description:Location(focus)
    end

    if Services.UIService:IsFullHelpEnabled() then
        Debug.Append(description, focus)
    end

    self:Render(description, highlight)
end

function View:RenderMessage(text)
    self:Render(Description.new(text))
end

return table.freeze(View)
