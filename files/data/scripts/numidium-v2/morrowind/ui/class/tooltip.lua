local UI = Numidium.UI
local LayoutVector = UI.LayoutVector
local Services = Numidium.Services
local Layout = require('scripts.numidium-v2.ui.layout')
local Magic = require('scripts.numidium-v2.morrowind.ui.tooltips.magic')
local View = require('scripts.numidium-v2.morrowind.ui.tooltips.view')
local Image = require('scripts.numidium-v2.morrowind.ui.components.image')
local StatBar = require('scripts.numidium-v2.morrowind.ui.components.stat_bar')

local Specialization = Numidium.Morrowind.Enum.Specialization
local specializations = {
    [Specialization.Combat] = 'Combat',
    [Specialization.Magic] = 'Magic',
    [Specialization.Stealth] = 'Stealth',
}

local ClassTooltip = {}
ClassTooltip.__index = ClassTooltip

function ClassTooltip.new(parent)
    local self = setmetatable({}, ClassTooltip)
    self.Tooltip = UI.Morrowind.Tooltip.new(parent)
    self.Root = self.Tooltip.Root
    self.Root.Name = 'ClassTooltip'

    return self
end

function ClassTooltip:Hide()
    self.Tooltip:Hide()
end

function ClassTooltip:Bind(widget, entries, index)
    -- A selection can swap two slots, so resolve the entry when the tooltip opens.
    self.Tooltip:Bind(widget, function() self:Render(entries[index]) end)
end

local function CreateLabel(parent, caption, centered)
    local label = UI.Morrowind.Label.new(parent, caption, LayoutVector.new(1, 0, 0, 18))
    label.TextAlignH = if centered then Numidium.Enum.Alignment.Center else Numidium.Enum.Alignment.Start
    label.TextAlignV = Numidium.Enum.Alignment.Center
    label.TextColor = UI.Morrowind.Constants.TextColor

    return label
end

local function CreateProgressBar(parent, name, size, current, maximum)
    local bar = StatBar.new(Numidium.Colors:FromHex(StatBar.Vitals[1].Color), size)
    bar.Root.Name = name
    bar.Caption.Name = name .. 'Text'
    bar.Root.Parent = parent
    bar:SetValue(current, maximum)
end

function ClassTooltip:Render(entry)
    if not entry then
        self:Hide()
        return
    end

    if self.Body and not (self.VitalView and entry.Vital) then
        self.Body:Destroy()
        self.VitalView = nil
    end

    if entry.Vital then
        self.VitalView = self.VitalView or View.new(self.Tooltip)
        self.VitalView:RenderVital(entry.Vital, entry.Bar)
        self.Body = self.VitalView.VitalRow
        return
    elseif entry.Effects then
        local view = View.new(self.Tooltip)
        view:RenderSpell(entry)
        self.Body = view.Body
        return
    end

    self.Body = Layout.Column(self.Tooltip.Content, 6, UI.Insets.new(6, 6, 6, 6))

    if entry.LevelProgress then
        self:ShowLevel(entry)
    elseif entry.Profile then
        self:ShowProfile(entry)
    elseif entry.Help then
        self:ShowText(entry.Help)
    elseif entry.MagicEffect then
        self:ShowStat(Magic.DescribeMagicEffect(entry.MagicEffect, entry.Name))
    elseif entry.Skills then
        self:ShowSpecialization(entry)
    else
        self:ShowStat(entry)
    end
end

function ClassTooltip:ShowLevel(entry)
    local width = math.max(180, Services.FontService:MeasureText(entry.Name).X)

    for _, line in entry.Multipliers do
        width = math.max(width, Services.FontService:MeasureText(line).X)
    end

    width = math.min(width + 14, UI.Root.AbsoluteSize.X - 4)
    self.Body.Size = LayoutVector.new(0, width, 0, 0)
    self.Body.FitHeightToContent = true
    self.Body.FlexAlignItems = Numidium.Enum.Alignment.Center
    self.Body.FlexGap = 2

    local title = CreateLabel(self.Body, entry.Name, true)
    title.TextColor = Numidium.Colors:FromHex('#dfc99f')
    title.TextWrapped = true
    title.FitHeightToContent = true

    CreateProgressBar(self.Body, 'LevelProgress', LayoutVector.new(0, 180, 0, 20), entry.LevelProgress, entry.Threshold)

    if #entry.Multipliers > 0 then
        local details = CreateLabel(self.Body, table.concat(entry.Multipliers, '\n'), true)
        details.TextWrapped = true
        details.FitHeightToContent = true
    end

    self.Root.Size = LayoutVector.new(0, width + 4, 0, self.Body.AbsoluteSize.Y + 4)
end

function ClassTooltip:ShowProfile(entry)
    local width = math.min(412, UI.Root.AbsoluteSize.X - 4)
    self.Body.Size = LayoutVector.new(0, width, 0, 0)
    self.Body.FitHeightToContent = true
    self.Body.FlexAlignItems = Numidium.Enum.Alignment.Center

    local heading = CreateLabel(self.Body, entry.Name, true)

    if entry.Specialization then
        self.Body.FlexGap = 8
        heading.TextColor = Numidium.Colors:FromHex('#dfc99f')
    end

    if entry.Texture then
        Image.new(self.Body, entry.Texture, LayoutVector.new(0, 259, 0, 133))
    end

    local text = CreateLabel(self.Body, entry.Description, not entry.Specialization)
    text.TextWrapped = true
    text.FitHeightToContent = true

    if entry.Specialization then
        local name = specializations[entry.Specialization] or string.gsub(entry.Specialization, '^%l', string.upper)
        local title = Services.L10NService:GetGameString('sSpecialization', 'Specialization')
        local value = Services.L10NService:GetGameString('sSpecialization' .. name, name)
        local footer = CreateLabel(self.Body, title .. ': ' .. value, true)

        footer.Name = 'ClassSpecialization'
        footer.TextWrapped = true
        footer.FitHeightToContent = true
    end

    if entry.Spells then
        for _, group in ipairs({'Ability', 'Power', 'Spell'}) do
            local names = {}

            for _, spell in ipairs(entry.Spells) do
                if spell.Type == group then
                    table.insert(names, spell.Name)
                end
            end

            if #names > 0 then
                local title = Services.L10NService:GetGameString('sType' .. group, group)
                local line = CreateLabel(self.Body, title .. ': ' .. table.concat(names, ', '), true)

                line.TextWrapped = true
                line.FitHeightToContent = true
            end
        end
    end

    self.Root.Size = LayoutVector.new(0, width + 4, 0, self.Body.AbsoluteSize.Y + 4)
end

function ClassTooltip:ShowSpecialization(entry)
    self.Body.FlexGap = 0

    local width = 138
    CreateLabel(self.Body, entry.Name, true)

    for _, skill in ipairs(entry.Skills) do
        CreateLabel(self.Body, skill.Name)
        width = math.max(width, Services.FontService:MeasureText(skill.Name).X)
    end

    self.Root.Size = LayoutVector.new(0, width + 16, 0, 16 + 18 * (#entry.Skills + 1))
end

function ClassTooltip:ShowStat(entry)
    local header = Layout.Row(self.Body, 8)
    header.Size = LayoutVector.new(1, 0, 0, 32)
    header.FlexAlignItems = Numidium.Enum.Alignment.Center

    if entry.Icon ~= '' then
        Image.new(header, entry.Icon, LayoutVector.new(0, 32, 0, 32))
    end

    local labels = Layout.Column(header)
    labels.Size = LayoutVector.new(0, 0, 1, 0)
    labels.FlexGrow = 1
    labels.FlexJustifyContent = Numidium.Enum.Justification.Center

    local name = CreateLabel(labels, entry.Name)
    name.TextColor = Numidium.Colors:FromHex('#dfc99f')
    name.Size = LayoutVector.new(1, 0, 0, 16)

    if entry.AttributeName or entry.SchoolName then
        local title = if entry.SchoolName then Services.L10NService:GetGameString('sSchool', 'School')
            else Services.L10NService:GetGameString('sGoverningAttribute', 'Governing Attribute')
        local governing = CreateLabel(labels, title .. ': ' .. (entry.SchoolName or entry.AttributeName))

        governing.Size = LayoutVector.new(1, 0, 0, 16)
    end

    self:ShowText(entry.Description, entry.SkillProgress)
end

function ClassTooltip:ShowText(description, skillProgress)
    local text = UI.Morrowind.Label.new()
    text.Text = description
    text.TextWrapped = true
    text.TextAlignH = Numidium.Enum.Alignment.Start
    text.TextColor = UI.Morrowind.Constants.TextColor
    text.MaxWidth = math.min(432, UI.Root.AbsoluteSize.X - 16)
    text.FitWidthToContent = true
    text.FitHeightToContent = true

    local width = math.max(320, text.AbsoluteSize.X)
    self.Body.Size = LayoutVector.new(0, width + 12, 0, 0)
    self.Body.FitHeightToContent = true
    text.Parent = self.Body

    if skillProgress ~= nil then
        local caption = Services.L10NService:GetGameString('sSkillProgress', 'Skill Progress')
        local title = CreateLabel(self.Body, caption, true)
        title.TextWrapped = true
        title.FitHeightToContent = true
        CreateProgressBar(self.Body, 'SkillProgress', LayoutVector.new(1, 0, 0, 20), skillProgress, 100)
    end

    self.Root.Size = LayoutVector.new(0, width + 16, 0, self.Body.AbsoluteSize.Y + 4)
end

return table.freeze(ClassTooltip)
