local UI = Numidium.UI
local LayoutVector = UI.LayoutVector
local GridTrack = UI.GridTrack
local Services = Numidium.Services
local CharacterService = Numidium.MorrowindServices.CharacterService
local L10NService = Services.L10NService
local Layout = require('scripts.numidium-v2.ui.layout')
local Picker = require('scripts.numidium-v2.morrowind.ui.class.picker')

local ClassStats = {}
ClassStats.__index = ClassStats

function ClassStats.new(window, onEdit)
    local self = ClassStats.GetOptions()
    self.Window = window
    self.OnEdit = onEdit
    self.Specialization = {}
    self.Attributes = {}
    self.Skills = {}
    self.Labels = {}
    self.Buttons = {}

    self:CreateColumns()

    return self
end

function ClassStats.GetOptions()
    local options = setmetatable({}, ClassStats)
    options:LoadOptions()
    return options
end

function ClassStats:LoadOptions()
    local attributes = CharacterService:GetAttributes()
    local skills = CharacterService:GetSkills()
    local byId = {}

    self.Specializations = {}

    for _, name in ipairs({'Combat', 'Magic', 'Stealth'}) do
        local entry = {
            Id = string.lower(name),
            Name = L10NService:GetGameString('sSpecialization' .. name, name),
            Skills = {},
        }

        table.insert(self.Specializations, entry)
        byId[entry.Id] = entry
    end

    for _, attribute in ipairs(attributes) do
        byId[attribute.Id] = attribute
    end

    for _, skill in ipairs(skills) do
        local specialization = byId[skill.Specialization]
        local attribute = byId[skill.GoverningAttribute]

        skill.AttributeName = attribute and attribute.Name
        byId[skill.Id] = skill
        table.insert(specialization.Skills, skill)
    end

    self.ById = byId
    self.AttributeOptions = attributes
end

function ClassStats:OpenPicker(kind, parent, selectChoice, cancel, focus)
    local title
    local groups = {}
    local width, height = 246, 140

    if kind == 'Specialization' then
        title = L10NService:GetGameString('sSpecializationMenu1', 'Choose a Specialization')
        groups[1] = {Items = self.Specializations}
    elseif kind == 'Attribute' then
        title = L10NService:GetGameString('sAttributesMenu1', 'Choose an Attribute')
        groups[1] = {Items = self.AttributeOptions}
        height = 230
    else
        title = L10NService:GetGameString('sSkillsMenu1', 'Choose a Skill')
        width, height = 486, 274

        for _, entry in ipairs(self.Specializations) do
            table.insert(groups, {Title = entry.Name, Items = entry.Skills})
            height = math.max(height, 112 + #entry.Skills * 18)
        end
    end

    local popup = Picker.new('ClassPicker', width, height, parent)
    popup:ShowChoices(title, groups, selectChoice, cancel, focus)
    return popup
end

function ClassStats:CreateColumns()
    local padding = if self.OnEdit then 6 else 10
    local columns = {GridTrack.Fraction(166), GridTrack.Fraction(166), GridTrack.Fraction(135)}

    if self.OnEdit then
        columns = {GridTrack.Fraction(1), GridTrack.Fraction(1), GridTrack.Fraction(1)}
    end

    local row = Layout.Grid(self.Window.Body, columns, {GridTrack.Fraction(1)}, UI.Insets.new(0, padding, 0, 0))
    row.Size = LayoutVector.new(1, 0, 0, 0)
    row.GridColumnGap = if self.OnEdit then 18 else 0
    row.FlexGrow = 1

    local general = Layout.Column(row)
    general.GridColumn = 1

    local specialization = Picker.CreateLabel(general, L10NService:GetGameString('sChooseClassMenu1', 'Specialization:'))
    self.Window:BindHelp(specialization, 'sCreateClassMenuHelp1')
    self:CreateStat(general, 'Specialization', self.Specialization, 1)

    local favorites = Picker.CreateLabel(general, L10NService:GetGameString('sChooseClassMenu2', 'Favorite Attributes:'))
    favorites.Size = LayoutVector.new(1, 0, 0, 23)
    favorites.TextAlignV = Numidium.Enum.Alignment.End
    self.Window:BindHelp(favorites, 'sCreateClassMenuHelp2')

    for index = 1, 2 do
        self:CreateStat(general, 'Favorite' .. index, self.Attributes, index)
    end

    self:CreateSkills(row, 'Major', L10NService:GetGameString('sChooseClassMenu3', 'Major Skills'), 0)
    self:CreateSkills(row, 'Minor', L10NService:GetGameString('sChooseClassMenu4', 'Minor Skills'), 5)
end

function ClassStats:CreateSkills(row, group, title, offset)
    local column = Layout.Column(row)
    column.GridColumn = if group == 'Major' then 2 else 3

    Picker.CreateLabel(column, title)

    for index = 1, 5 do
        self:CreateStat(column, group .. index, self.Skills, offset + index)
    end
end

function ClassStats:CreateStat(column, name, values, index)
    local widget, label

    if self.OnEdit then
        local item = Picker.CreateItem(column, '', false, function()
            self.OnEdit(values, index)
        end)

        self.Buttons[values] = self.Buttons[values] or {}
        self.Buttons[values][index] = item.Root
        widget, label = item.Root, item.Label
    else
        label = Picker.CreateLabel(column, '')
        label.TextColor = UI.Morrowind.Constants.TextColor
        widget = label
    end

    widget.Name = name
    self.Window:BindTooltip(widget, values, index)

    self.Labels[values] = self.Labels[values] or {}
    self.Labels[values][index] = label
end

function ClassStats:SetStat(values, index, entry)
    values[index] = entry
    self.Labels[values][index].Text = if entry then entry.Name else ''
end

function ClassStats:ShowClass(record)
    self.Window:HideTooltip()
    self:SetStat(self.Specialization, 1, self.ById[record.Specialization])

    for index, id in ipairs(record.FavoriteAttributes) do
        self:SetStat(self.Attributes, index, self.ById[id])
    end

    for index, id in ipairs(record.MajorSkills) do
        self:SetStat(self.Skills, index, self.ById[id])
    end

    for index, id in ipairs(record.MinorSkills) do
        self:SetStat(self.Skills, index + 5, self.ById[id])
    end
end

return table.freeze(ClassStats)
