local UI = Numidium.UI
local LayoutVector = UI.LayoutVector
local Alignment = Numidium.Enum.Alignment
local L10N = Numidium.Services.L10NService
local Translate = L10N.GetContext('Interface')
local Layout = require('scripts.numidium-v2.ui.layout')
local Picker = require('scripts.numidium-v2.morrowind.ui.class.picker')
local Magic = require('scripts.numidium-v2.morrowind.ui.tooltips.magic')
local Rules = require('scripts.numidium-v2.morrowind.magic_rules')
local Image = require('scripts.numidium-v2.morrowind.ui.components.image')

local EffectEditor = {}
EffectEditor.__index = EffectEditor

local function NextRange(flags, current)
    for offset = 1, 3 do
        local range = (current + offset) % 3

        if Rules.AllowsRange(flags, range) then
            return range
        end
    end
end

function EffectEditor.NewEffect(id, flags, stat)
    local initial = if not Rules.AllowsRange(flags, 1) then 2 elseif not Rules.AllowsRange(flags, 0) then 1 else 0

    return {
        EffectId = id,
        Range = NextRange(flags, initial),
        SkillId = if bit32.btest(flags, 1) then stat else '',
        AttributeId = if bit32.btest(flags, 2) then stat else '',
        Min = 1, Max = 1, Duration = 1, Area = 0,
    }
end

function EffectEditor.new(parent, effect, editing, update, finish, constant)
    local self = setmetatable({}, EffectEditor)
    self.Window = Picker.new('EditEffect', 362, 310, parent)
    self.Effect = effect
    self.Flags = Numidium.Morrowind.Records.MagicEffects:Get(effect.EffectId).Flags
    self.Update = update
    self.Sliders = {}
    self.Values = {}

    local body = self.Window.Body
    local description = Magic.DescribeEffect(effect)
    local heading = Layout.Row(body, 10)

    heading.Size = LayoutVector.new(1, 0, 0, 26)
    heading.FlexAlignItems = Alignment.Center
    Image.new(heading, description.Icon, LayoutVector.new(0, 16, 0, 16))

    local name = Picker.CreateLabel(heading, description.Name)
    name.Size = LayoutVector.new(0, 0, 0, 20)
    name.FlexGrow = 1

    local row = self:CreateLine('Range', 42)
    row.Visible = not constant
    self.Range = Picker.CreateButton(row, '', 50, function()
        effect.Range = NextRange(self.Flags, effect.Range)

        if effect.Range == 0 then
            effect.Area = 0
            self.Sliders.Area.Value = 0
            self:SetLabel('Area')
        end

        self:UpdateRange()
        self.Update()
    end)

    if not bit32.btest(self.Flags, 8) then
        local magnitude = self:CreateLine('Magnitude', 70)
        local column = Layout.Column(magnitude)

        column.Size = LayoutVector.new(0, 0, 1, 0)
        column.FlexGrow = 1
        self:AddSlider(column, 'Min', 1, 100)
        self:AddSlider(column, 'Max', 1, 100)
    end

    if not constant and not bit32.btest(self.Flags, 4) then
        self:AddSlider(self:CreateLine('Duration', 40), 'Duration', 1, 1440)
    end

    self.Area = self:CreateLine('Area', 40)
    self:AddSlider(self.Area, 'Area', 0, 50)
    self:UpdateRange()

    local spacer = UI.Frame.new()
    spacer.Size = LayoutVector.new(1, 0, 0, 0)
    spacer.FlexGrow = 1
    spacer.Parent = body

    local footer = self.Window:CreateFooter()

    if editing then
        Picker.CreateButton(footer, L10N:GetGameString('sDelete', 'Delete'), 66, function() finish('Delete') end)
    end

    local accept = Picker.CreateButton(footer, Translate('OK'), 48, function() finish('OK') end)
    Picker.CreateButton(footer, Translate('Cancel'), 70, function() finish('Cancel') end)
    self.Window.Modal.Open(if constant then accept.Root else self.Range.Root)
    return self
end

function EffectEditor:CreateLine(key, height)
    local row = Layout.Row(self.Window.Body)
    row.Size = LayoutVector.new(1, 0, 0, height)
    row.FlexAlignItems = Alignment.Start

    local label = Picker.CreateLabel(row, L10N:GetGameString('s' .. key, key))
    label.Size = LayoutVector.new(0, 122, 0, 24)

    if key == 'Duration' or key == 'Area' then
        label.FlexAlignSelf = Alignment.End
    end

    self.Window:BindHelp(label, 's' .. key .. 'Des')
    return row
end

function EffectEditor:AddSlider(parent, key, minimum, maximum)
    local column = Layout.Column(parent)
    column.Size = LayoutVector.new(0, 210, 0, 34)

    local label = Picker.CreateLabel(column, '', true)
    label.TextColor = UI.Morrowind.Constants.TextColor
    self.Values[key] = label

    local slider = UI.Morrowind.Slider.new()
    slider.Maximum = maximum
    slider.Minimum = minimum
    slider.Step = 1
    slider.Value = self.Effect[key]
    slider.Root.Name = key
    slider.Root.Size = LayoutVector.new(1, 0, 0, 14)
    slider.Root.Parent = column

    self.Sliders[key] = slider
    self:SetLabel(key)
    slider.ValueChanged:Connect(function(value)
        self.Effect[key] = value

        if self.Effect.Max < self.Effect.Min then
            self.Effect.Max = self.Effect.Min
            self.Sliders.Max.Value = self.Effect.Max
            self:SetLabel('Max')
        end

        self:SetLabel(key)
        self.Update()
    end)
end

function EffectEditor:SetLabel(key)
    local prefix = if key == 'Max' then L10N:GetGameString('sTo', 'to') .. ' ' else ''
    self.Values[key].Text = prefix .. self.Effect[key]
end

function EffectEditor:UpdateRange()
    local range = Magic.DescribeEffect(self.Effect).Range
    self.Range.Label.Text = L10N:GetGameString('sRange' .. range, range)
    self.Area.Visible = self.Effect.Range ~= 0
end

function EffectEditor:Destroy()
    self.Window:Destroy()
end

return table.freeze(EffectEditor)
