local UI = Numidium.UI
local LayoutVector = UI.LayoutVector
local Services = Numidium.Services
local L10NService = Services.L10NService
local LocalizeInterface = L10NService.GetContext('Interface')
local Layout = require('scripts.numidium-v2.ui.layout')
local Picker = require('scripts.numidium-v2.morrowind.ui.class.picker')
local ClassStats = require('scripts.numidium-v2.morrowind.ui.class.stats')

local defaultSkills = {
    'Block', 'Armorer', 'MediumArmor', 'HeavyArmor', 'BluntWeapon',
    'LongBlade', 'Axe', 'Spear', 'Athletics', 'Enchant',
}

local Form = {}
Form.__index = Form

function Form.new(submit, onBack)
    local self = setmetatable({}, Form)
    self.Submit = submit
    self.OnBack = onBack
    self.Window = Picker.new('CustomClass', 498, 196)
    self.Description = ''

    self:CreateNameField()
    self.Stats = ClassStats.new(self.Window, function(values, index) self:OpenPicker(values, index) end)
    local previous = Services.MorrowindCharacterService:GetCustomClass()

    if previous then
        self.Name.Text = previous.Name
        self.Description = previous.Description
        self.Stats:ShowClass(previous)
    else
        self:SelectDefaults()
    end

    self:CreateFooter()

    return self
end

function Form:SelectDefaults()
    local stats = self.Stats
    stats:SetStat(stats.Specialization, 1, stats.Specializations[1])
    stats:SetStat(stats.Attributes, 1, stats.ById.Strength)
    stats:SetStat(stats.Attributes, 2, stats.ById.Agility)

    for index, id in ipairs(defaultSkills) do
        stats:SetStat(stats.Skills, index, stats.ById[id])
    end
end

function Form:Open()
    self.Window.Modal.Open(self.Name)
end

function Form:CreateNameField()
    local row = Layout.Row(self.Window.Body, 8)
    row.Size = LayoutVector.new(1, 0, 0, 22)
    row.FlexAlignItems = Numidium.Enum.Alignment.Center

    local caption = Picker.CreateLabel(row, L10NService:GetGameString('sName', 'Name'))
    caption.MinWidth = 54
    caption.FitWidthToContent = true

    self.Name = UI.TextBox.new()
    self.Name.Name = 'ClassName'
    self.Name.Text = L10NService:GetGameString('sCustomClassName', 'Adventurer')
    self.Name.Size = LayoutVector.new(0, 0, 1, 0)
    self.Name.FlexGrow = 1
    self.Name.Parent = row
end

function Form:CreateFooter()
    local footer = self.Window:CreateFooter()
    local caption = L10NService:GetGameString('sCreateClassMenu1', 'Class Description')

    self.DescriptionButton = Picker.CreateButton(footer, caption, 148, function() self:EditDescription() end)
    Picker.CreateButton(footer, LocalizeInterface('Back'), 58, function() self:Back() end)
    Picker.CreateButton(footer, LocalizeInterface('OK'), 48, function() self:Confirm() end)
end

function Form:OpenPicker(values, index)
    self.Window:HideTooltip()

    local title
    local groups = {}
    local width, height = 246, 140

    if values == self.Stats.Specialization then
        title = L10NService:GetGameString('sSpecializationMenu1', 'Choose a Specialization')
        groups[1] = {Items = self.Stats.Specializations}
    elseif values == self.Stats.Attributes then
        title = L10NService:GetGameString('sAttributesMenu1', 'Choose an Attribute')
        groups[1] = {Items = self.Stats.AttributeOptions}
        height = 230
    else
        title = L10NService:GetGameString('sSkillsMenu1', 'Choose a Skill')
        width, height = 486, 274

        for _, entry in ipairs(self.Stats.Specializations) do
            table.insert(groups, {Title = entry.Name, Items = entry.Skills})
            height = math.max(height, 112 + #entry.Skills * 18)
        end
    end

    self.Popup = Picker.new('ClassPicker', width, height, self.Window.Modal.Content)
    self.Popup:ShowChoices(title, groups, function(choice)
        self:Select(values, index, choice)
    end, function() self:ClosePopup() end, self.Stats.Buttons[values][index])
end

function Form:Select(values, index, choice)
    -- Both skill columns share one list so an existing choice swaps across columns too.
    local previous = table.find(values, choice)

    if previous then
        self.Stats:SetStat(values, previous, values[index])
    end

    self.Stats:SetStat(values, index, choice)

    self:ClosePopup()
end

function Form:EditDescription()
    self.Window:HideTooltip()
    self.Popup = Picker.new('ClassDescriptionDialog', 242, 247, self.Window.Modal.Content)
    self.Popup:ShowDescription(self.Description, function(text)
        self.Description = text
        self:ClosePopup()
    end, self.DescriptionButton.Root)
end

function Form:ClosePopup()
    if self.Popup then
        self.Popup:Destroy()
        self.Popup = nil
    end
end

function Form:Back()
    if self.Popup then
        self:ClosePopup()
        return
    end

    self.Window:HideTooltip()
    self.Window.Modal.Close()
    self.OnBack()
end

function Form:Confirm()
    if self.Popup then
        return
    end

    local name = self.Name.Text:match('^%s*(.-)%s*$')

    if name == '' or #name > 64 or name:find('%c') then
        self.Name:Focus()
        return
    end

    local stats = self.Stats
    local fields = {name, self.Description, stats.Specialization[1].Id, stats.Attributes[1].Id, stats.Attributes[2].Id}

    for _, skill in ipairs(stats.Skills) do
        table.insert(fields, skill.Id)
    end

    self.Submit(1, fields)
end

function Form:Destroy()
    self:ClosePopup()
    self.Window:Destroy()
end

return table.freeze(Form)
