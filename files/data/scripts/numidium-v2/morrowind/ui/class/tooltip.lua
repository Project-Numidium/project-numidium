local UI = Numidium.UI
local LayoutVector = UI.LayoutVector
local Services = Numidium.Services
local Layout = require('scripts.numidium-v2.ui.layout')
local SpellEffect = require('scripts.numidium-v2.morrowind.ui.spell_effect')
local Image = require('scripts.numidium-v2.morrowind.ui.components.image')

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

function ClassTooltip:Render(entry)
    if not entry then
        self:Hide()
        return
    end

    if self.Body then
        self.Body:Destroy()
    end

    self.Body = Layout.Column(self.Tooltip.Content, 6, UI.Insets.new(6, 6, 6, 6))

    if entry.Effects then
        self:ShowSpell(entry)
    elseif entry.Profile then
        self:ShowProfile(entry)
    elseif entry.Help then
        self:ShowText(entry.Help, 0)
    elseif entry.Skills then
        self:ShowSpecialization(entry)
    else
        self:ShowStat(entry)
    end
end

function ClassTooltip:ShowSpell(spell)
    local constant = spell.Type == 'Ability'
    local width = Services.FontService:MeasureText(spell.Name).X

    for _, effect in ipairs(spell.Effects) do
        local text = SpellEffect.Describe(effect, constant)
        width = math.max(width, 24 + Services.FontService:MeasureText(text).X)
    end

    self.Body.FlexGap = 0
    self.Body.Size = LayoutVector.new(0, math.min(width + 12, UI.Root.AbsoluteSize.X - 4), 0, 0)
    self.Body.FitHeightToContent = true
    CreateLabel(self.Body, spell.Name, true)

    for _, effect in ipairs(spell.Effects) do
        local row = SpellEffect.new(effect, constant)
        row.Parent = self.Body
    end

    local size = self.Body.AbsoluteSize
    self.Root.Size = LayoutVector.new(0, size.X + 4, 0, size.Y + 4)
end

function ClassTooltip:ShowProfile(entry)
    local width = math.min(412, UI.Root.AbsoluteSize.X - 4)
    self.Body.Size = LayoutVector.new(0, width, 0, 0)
    self.Body.FitHeightToContent = true
    self.Body.FlexAlignItems = Numidium.Enum.Alignment.Center

    CreateLabel(self.Body, entry.Name, true)

    if entry.Texture then
        Image.new(self.Body, entry.Texture, LayoutVector.new(0, 259, 0, 133))
    end

    local text = CreateLabel(self.Body, entry.Description, true)
    text.TextWrapped = true
    text.FitHeightToContent = true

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

    if entry.AttributeName then
        local title = Services.L10NService:GetGameString('sGoverningAttribute', 'Governing Attribute')
        local governing = CreateLabel(labels, title .. ': ' .. entry.AttributeName)

        governing.Size = LayoutVector.new(1, 0, 0, 16)
    end

    self:ShowText(entry.Description, 38)
end

function ClassTooltip:ShowText(description, headerHeight)
    local text = UI.Morrowind.Label.new()
    text.Text = description
    text.TextWrapped = true
    text.TextAlignH = Numidium.Enum.Alignment.Start
    text.TextColor = UI.Morrowind.Constants.TextColor
    text.MaxWidth = math.min(432, UI.Root.AbsoluteSize.X - 16)
    text.FitWidthToContent = true
    text.FitHeightToContent = true

    local size = text.AbsoluteSize
    local width = math.max(320, size.X)

    self.Root.Size = LayoutVector.new(0, width + 16, 0, size.Y + 16 + headerHeight)
    text.Parent = self.Body
end

return table.freeze(ClassTooltip)
