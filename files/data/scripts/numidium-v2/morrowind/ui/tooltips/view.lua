local UI = Numidium.UI
local LayoutVector = UI.LayoutVector
local Alignment = Numidium.Enum.Alignment
local Services = Numidium.Services
local FontService = Services.FontService
local Layout = require('scripts.numidium-v2.ui.layout')
local Image = require('scripts.numidium-v2.morrowind.ui.components.image')
local StatBar = require('scripts.numidium-v2.morrowind.ui.components.stat_bar')
local SpellEffect = require('scripts.numidium-v2.morrowind.ui.spell_effect')
local Description = require('scripts.numidium-v2.morrowind.ui.tooltips.description')
local Debug = require('scripts.numidium-v2.morrowind.ui.tooltips.debug')
local Item = require('scripts.numidium-v2.morrowind.ui.tooltips.item')
local Magic = require('scripts.numidium-v2.morrowind.ui.tooltips.magic')

local normal = Numidium.Colors:FromHex('#000000')
local owned = Numidium.Colors:FromHex('#260000')
local titleColor = Numidium.Colors:FromHex('#dfc99f')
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

    for _, line in description.Lines do
        width = math.max(width, FontService:MeasureText(line).X)
    end

    for _, effect in description.Effects do
        if not effect.Unknown then
            local text = SpellEffect.Describe(effect, description.Constant)
            width = math.max(width, 24 + FontService:MeasureText(text).X)
        end
    end

    if description.Charge then
        width = math.max(width, 140 + FontService:MeasureText(chargeLabel).X)
    end

    return math.min(width + 16, 500, UI.Root.AbsoluteSize.X - 4)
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

local function CreateHeader(body, description, width)
    local parent = body

    if description.Icon then
        parent = CreateRow(body, 32)
        Image.new(parent, description.Icon, LayoutVector.new(0, 32, 0, 32))
        width = math.min(width - 38, FontService:MeasureText(description.Title).X + 2)
    end

    local label = CreateLabel(parent, description.Title, width)
    label.TextColor = titleColor
    label.MinHeight = 20
end

local function CreateCharge(body, description)
    local row = CreateRow(body, 24)
    local bar = StatBar.new(chargeColor)

    CreateLabel(row, chargeLabel, FontService:MeasureText(chargeLabel).X + 2)
    bar.Root.Size = LayoutVector.new(0, 130, 0, 18)
    bar:SetValue(description.Charge, description.MaxCharge)
    bar.Root.Parent = row
end

function View:Render(description, highlight)
    if self.Body then
        self.Body:Destroy()
    end

    self.Tooltip.Background.ColorTint = if highlight then owned else normal

    local width = Measure(description)
    local body = Layout.Column(self.Tooltip.Content, 0, UI.Insets.new(6, 4, 6, 4))
    body.Size = LayoutVector.new(0, width, 0, 0)
    body.FitHeightToContent = true
    self.Body = body

    CreateHeader(body, description, width - 12)

    for _, line in description.Lines do
        CreateLabel(body, line, width - 12)
    end

    for _, effect in description.Effects do
        if effect.Unknown then
            CreateLabel(body, '?', width - 12)
        else
            local row = SpellEffect.new(effect, description.Constant)
            row.Parent = body
        end
    end

    if description.Charge then
        CreateCharge(body, description)
    end

    self.Tooltip.Root.Size = LayoutVector.new(0, width + 4, 0, body.AbsoluteSize.Y + 4)
end

function View:RenderItem(item, world, highlight)
    local description = Item.Describe(item, GetSkills(), world)

    if Services.UIService:IsFullHelpEnabled() then
        Debug.Append(description, item)
    end

    self:Render(description, highlight)
end

function View:RenderSpell(spell)
    self:Render(Magic.DescribeSpell(spell, GetSkills()))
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
