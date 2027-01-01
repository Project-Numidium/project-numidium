local UI = Numidium.UI
local MorrowindUI = UI.Morrowind
local LayoutVector = UI.LayoutVector
local Alignment = Numidium.Enum.Alignment
local Services = Numidium.Services
local CharacterService = Numidium.MorrowindServices.CharacterService
local L10NService = Services.L10NService
local LocalizeInterface = L10NService.GetContext('Interface')
local Layout = require('scripts.numidium-v2.ui.layout')
local Picker = require('scripts.numidium-v2.morrowind.ui.class.picker')
local StatBar = require('scripts.numidium-v2.morrowind.ui.components.stat_bar')
local Textures = require('scripts.numidium-v2.morrowind.ui.components.textures')
local Image = require('scripts.numidium-v2.morrowind.ui.components.image')

local categories = {
    {Type = 'Ability', Key = 'sTypeAbility', Title = 'Abilities'},
    {Type = 'Power', Key = 'sTypePower', Title = 'Powers'},
    {Type = 'Spell', Key = 'sTypeSpell', Title = 'Spells'},
}

local ReviewDialog = {}
ReviewDialog.__index = ReviewDialog

local function GetColor(key, default)
    local value = L10NService:GetFallbackString('FontColor_color_' .. key)
    if value == '' then
        return Numidium.Colors:FromHex(default)
    end

    local rgb = string.split(value, ',')

    return Numidium.Colors:FromRGB(tonumber(rgb[1]), tonumber(rgb[2]), tonumber(rgb[3]))
end

local function CreateLabel(parent, text, right)
    local label = Picker.CreateLabel(parent, text)
    label.TextColor = MorrowindUI.Constants.TextColor
    label.TextAlignH = if right then Alignment.End else Alignment.Start
    label.Size = LayoutVector.new(0, 0, 1, 0)
    label.FlexGrow = 1

    return label
end

local function CreateSection(parent, height, gap, padding)
    local frame = MorrowindUI.Box.new(parent, LayoutVector.new(1, 0, 0, height))
    return Layout.Column(frame, gap, padding)
end

function ReviewDialog.new(submit, options)
    local self = setmetatable({}, ReviewDialog)
    self.Submit = submit
    self.Options = options
    self.Data = CharacterService:GetCharacterReview()
    self.Buttons = {}
    self.Window = Picker.new('CharacterReview', 541, 428)
    self.Window.Body.FlexGap = 8

    local columns = Layout.Row(self.Window.Body, 8)
    columns.Size = LayoutVector.new(1, 0, 0, 0)
    columns.FlexGrow = 1

    local left = Layout.Column(columns, 9)
    left.Size = LayoutVector.new(0, 265, 1, 0)

    self:CreateProfile(left)
    self:CreateBars(left)
    self:CreateAttributes(left)
    self:CreateSkillPanel(columns)
    self:CreateFooter()
    self:ConnectInputs()

    self.Window.Modal.Open(self.Buttons.OK.Root)
    return self
end

function ReviewDialog:Choose(action)
    self.Submit(table.find(self.Options, action))
end

function ReviewDialog:CreateProfileRow(parent, action, caption, value, tooltip)
    local row = Layout.Row(parent, 6)
    row.Size = LayoutVector.new(1, 0, 0, 23)
    row.FlexAlignItems = Alignment.Center

    local width = if action == 'Name' then 68 else 60
    local button = Picker.CreateButton(row, caption, width, function() self:Choose(action) end)
    button.Root.Name = action .. 'Button'
    button.Root.Size = LayoutVector.new(0, 0, 0, 23)
    self.Buttons[action] = button

    local label = CreateLabel(row, value, true)
    label.Name = action .. 'Value'

    if tooltip then
        tooltip.Profile = true
        tooltip.Name = value
        self.Window:BindTooltip(label, {tooltip}, 1)
    end
end

function ReviewDialog:CreateProfile(parent)
    local profile = CreateSection(parent, 126, 6, UI.Insets.new(8, 8, 8, 8))
    local data = self.Data

    local signName = ''
    local signTooltip

    for _, sign in ipairs(CharacterService:GetBirthSigns()) do
        if sign.Id == data.BirthSignId then
            signName = sign.Name
            signTooltip = {Texture = sign.Texture, Description = sign.Description, Spells = sign.Spells}
            break
        end
    end

    self:CreateProfileRow(profile, 'Name', L10NService:GetGameString('sName', 'Name'), data.Name)
    self:CreateProfileRow(profile, 'Race', L10NService:GetGameString('sRace', 'Race'), data.Race, {
        Description = data.RaceDescription,
    })
    self:CreateProfileRow(profile, 'Class', L10NService:GetGameString('sClass', 'Class'), data.Class, {
        Description = data.ClassDescription,
        Specialization = data.Specialization,
    })
    self:CreateProfileRow(profile, 'BirthSign', L10NService:GetGameString('sBirthSign', 'Sign'), signName, signTooltip)
end

function ReviewDialog:CreateBars(parent)
    local bars = CreateSection(parent, 72, 1, UI.Insets.new(8, 8, 8, 8))

    for _, stat in StatBar.Vitals do
        local value = self.Data[stat.Id]
        local title = L10NService:GetGameString(stat.Key, stat.Id)

        local row = Layout.Row(bars)
        row.Name = stat.Id
        row.Size = LayoutVector.new(1, 0, 0, 18)
        CreateLabel(row, title)

        local bar = StatBar.new(GetColor(stat.ColorKey, stat.Color))
        bar:SetValue(value, value)
        bar.Root.Parent = row

        self.Window:BindTooltip(row, {{Vital = stat, Bar = bar}}, 1)
    end
end

function ReviewDialog:CreateStat(parent, stat, indent)
    local row = Layout.Row(parent, 4, UI.Insets.new(indent, 0, 0, 0))
    row.Name = stat.Id
    row.Size = LayoutVector.new(1, 0, 0, 18)

    CreateLabel(row, stat.Name)

    local value = self.Data.Values[stat.Id]
    local base = self.Data.BaseValues[stat.Id]
    local number = CreateLabel(row, tostring(value), true)
    number.Size = LayoutVector.new(0, 36, 1, 0)
    number.FlexGrow = 0

    if value > base then
        number.TextColor = GetColor('positive', '#dfc99f')
    elseif value < base then
        number.TextColor = GetColor('negative', '#c83c1e')
    end

    self.Window:BindTooltip(row, {stat}, 1)
end

function ReviewDialog:CreateAttributes(parent)
    local column = CreateSection(parent, 156, 0, UI.Insets.new(8, 4, 8, 8))
    self.Attributes = {}

    for _, stat in ipairs(CharacterService:GetAttributes()) do
        self.Attributes[stat.Id] = stat
        self:CreateStat(column, stat, 0)
    end
end

function ReviewDialog:CreateGroup(key, title, first)
    if not first then
        local separator = Layout.Cell(self.Rows, UI.Insets.new(10, 8, 4, 8))
        separator.Size = LayoutVector.new(1, 0, 0, 18)

        Image.new(separator, Textures.BorderTextures.Thin.Top, LayoutVector.new(1, 0, 1, 0), true)
    end

    Picker.CreateLabel(self.Rows, L10NService:GetGameString(key, title))
end

function ReviewDialog:CreateSkillPanel(parent)
    local frame = MorrowindUI.Box.new(parent, LayoutVector.new(0, 0, 1, 0))
    frame.FlexGrow = 1

    self.Scroll = MorrowindUI.ScrollPanel.new()
    self.Scroll.Root.Parent = Layout.Cell(frame, UI.Insets.new(8, 6, 6, 6))
    self.Scroll.Content.FitHeightToContent = true

    self.Rows = Layout.Column(self.Scroll.Content, 0, UI.Insets.new(0, 0, 4, 0))
    self.Rows.Size = LayoutVector.new(1, 0, 0, 0)
    self.Rows.FitHeightToContent = true

    local skills = CharacterService:GetSkills()
    local byId = {}

    for _, skill in ipairs(skills) do
        skill.AttributeName = self.Attributes[skill.GoverningAttribute].Name
        byId[skill.Id] = skill
    end

    self:CreateGroup('sSkillClassMajor', 'Major Skills', true)
    self:CreateSkills(self.Data.MajorSkills, byId)

    self:CreateGroup('sSkillClassMinor', 'Minor Skills')
    self:CreateSkills(self.Data.MinorSkills, byId)

    self:CreateGroup('sSkillClassMisc', 'Misc Skills')

    for _, skill in ipairs(skills) do
        if byId[skill.Id] then
            self:CreateStat(self.Rows, skill, 10)
        end
    end

    for _, category in ipairs(categories) do
        self:CreateSpells(category)
    end
end

function ReviewDialog:CreateSkills(ids, remaining)
    for _, id in ipairs(ids) do
        if remaining[id] then
            self:CreateStat(self.Rows, remaining[id], 10)
            remaining[id] = nil
        end
    end
end

function ReviewDialog:CreateSpells(category)
    self:CreateGroup(category.Key, category.Title)

    for _, spell in ipairs(self.Data.Spells) do
        if spell.Type == category.Type then
            local row = Layout.Row(self.Rows, 0, UI.Insets.new(10, 0, 0, 0))
            row.Name = spell.Id
            row.Size = LayoutVector.new(1, 0, 0, 18)
            CreateLabel(row, spell.Name)
            self.Window:BindTooltip(row, {spell}, 1)
        end
    end
end

function ReviewDialog:CreateFooter()
    local footer = self.Window:CreateFooter()
    local back = L10NService:GetGameString('sBack', 'Back')

    self.Buttons.Back = Picker.CreateButton(footer, back, 58, function() self:Choose('Back') end)
    self.Buttons.OK = Picker.CreateButton(footer, LocalizeInterface('OK'), 48, function() self:Choose('OK') end)
end

function ReviewDialog:ConnectInputs()
    local order = {'Name', 'Race', 'Class', 'BirthSign', 'Back', 'OK'}

    for index, key in ipairs(order) do
        self.Buttons[key].Root.GamepadButtonDown:Connect(function(event)
            local button = event.ButtonName

            if button == 'dpup' or button == 'dpleft' then
                self.Buttons[order[(index - 2) % #order + 1]].Root:Focus()
            elseif button == 'dpdown' or button == 'dpright' then
                self.Buttons[order[index % #order + 1]].Root:Focus()
            end
        end)
    end

    Services.UserInputService.KeyDown:Connect(function(event)
        if event.ScanCodeName == 'Escape' then
            self:Choose('Back')
        end
    end, self.Window.Modal.Root)

    Services.UserInputService.GamepadButtonDown:Connect(function(event)
        if event.ButtonName == 'b' then
            self:Choose('Back')
        elseif event.ButtonName == 'x' then
            self:Choose('OK')
        end
    end, self.Window.Modal.Root)
end

function ReviewDialog:Destroy()
    self.Window:Destroy()
end

return table.freeze(ReviewDialog)
