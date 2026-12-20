local UI = Numidium.UI
local LayoutVector = UI.LayoutVector
local GridTrack = UI.GridTrack
local Records = Numidium.Morrowind.Records
local CharacterService = Numidium.Services.MorrowindCharacterService
local L10NService = Numidium.Services.L10NService
local Layout = require('scripts.numidium-v2.ui.layout')
local PanelLayout = require('scripts.numidium-v2.morrowind.ui.inventory.panel_layout')
local StatBar = require('scripts.numidium-v2.morrowind.ui.components.stat_bar')
local ClassTooltip = require('scripts.numidium-v2.morrowind.ui.class.tooltip')
local Textures = require('scripts.numidium-v2.morrowind.ui.components.textures')
local vitals = {
    {Id = 'Health', Key = 'sHealth', Help = 'sHealthDesc', Color = '#c83c1e'},
    {Id = 'Magicka', Key = 'sMagic', Help = 'sMagDesc', Color = '#35459f'},
    {Id = 'Fatigue', Key = 'sFatigue', Help = 'sFatDesc', Color = '#00963c'},
}
local increased = Numidium.Colors:FromHex('#707ecf')
local decreased = Numidium.Colors:FromHex('#b03020')
local Stats = {}
Stats.__index = Stats

local function GameString(key, fallback)
    return L10NService:GetGameString(key, fallback)
end

local function Setting(key, fallback)
    local setting = Records.GameSettings:Get(key)
    return if setting then setting.Value else fallback
end

function Stats.new(window)
    local self = setmetatable({}, Stats)
    self.Tooltip = ClassTooltip.new(window.Root.Parent)
    self.Attributes = CharacterService:GetAttributes()
    self.Skills = CharacterService:GetSkills()
    self.Names = {}
    self.Bars = {}
    self.Values = {}

    for _, entry in self.Attributes do
        self.Names[entry.Id] = entry.Name
    end

    for _, entry in self.Skills do
        self.Names[entry.Id] = entry.Name
        entry.AttributeName = self.Names[entry.GoverningAttribute]
    end

    local content = window.Root:FindFirstDescendantByName('InnerContent')
    local grid = Layout.Grid(content, {GridTrack.Fraction(45), GridTrack.Fraction(55)},
        {GridTrack.Fraction(1)}, UI.Insets.new(8, 8, 8, 8))
    grid.GridColumnGap = 8

    local left = Layout.Column(grid, 8)
    local bars = PanelLayout.Section(left, 66)

    for _, stat in vitals do
        local row = PanelLayout.Row(bars)
        local title = GameString(stat.Key, stat.Id)
        local bar = StatBar.new(Numidium.Colors:FromHex(stat.Color))

        PanelLayout.Label(row, title)
        bar.Root.Parent = row
        self.Bars[stat.Id] = bar
        self.Tooltip:Bind(row, {{Name = title, Description = GameString(stat.Help, ''), Icon = Textures.StatIcons[stat.Id]}}, 1)
    end

    local profile = PanelLayout.Section(left, 65)
    self.Level = self:CreateField(profile, GameString('sLevel', 'Level'), function() return self:LevelTooltip() end)
    self.Race = self:CreateField(profile, GameString('sRace', 'Race'), function() return self.RaceInfo end)
    self.Class = self:CreateField(profile, GameString('sClass', 'Class'), function() return self.ClassInfo end)

    local attributes = PanelLayout.Section(left, 0)

    for _, entry in self.Attributes do
        self:CreateStat(attributes, entry, false)
    end

    local scroll, frame = PanelLayout.Scroll(grid)
    frame.GridColumn = 2
    self.Scroll = scroll

    return self
end

function Stats:CreateField(parent, name, tooltip, indent)
    local row = PanelLayout.Row(parent, indent)
    local label = PanelLayout.Label(row, name)
    local value = PanelLayout.Label(row, '', true)

    label.TextColor = Numidium.Colors:FromHex('#dfc99f')
    self.Tooltip.Tooltip:Bind(row, function() self.Tooltip:Render(tooltip()) end)
    return value
end

function Stats:CreateStat(parent, entry, skill)
    local field = self:CreateField(parent, entry.Name, function()
        local stat = if skill then self.Stats.Skills[entry.Id] else self.Stats.Attributes[entry.Id]
        local data = table.clone(entry)

        if skill and stat and stat.Progress and stat.Base < 100 then
            data.Description ..= string.format('\n\n%d/100', math.floor(stat.Progress * 100))
        end

        return data
    end, if skill then 10 else 0)

    field.Name = entry.Id
    field.FlexGrow = 0
    field.Size = LayoutVector.new(0, 36, 1, 0)
    self.Values[entry.Id] = {Field = field, Skill = skill}
end

function Stats:LevelTooltip()
    local lines = {string.format('%d/%d', self.Stats.LevelProgress or 0, Setting('iLevelUpTotal', 10))}
    local increases = self.Character.SkillIncreases or {}

    for _, attribute in self.Attributes do
        local count = math.min(10, increases[attribute.Id] or 0)
        local stat = self.Stats.Attributes[attribute.Id]
        local multiplier = Setting(string.format('iLevelUp%02dMult', count), 1)

        if stat and stat.Base and count > 0 then
            multiplier = math.min(multiplier, 100 - stat.Base)

            if multiplier > 1 then
                table.insert(lines, attribute.Name .. ' x' .. multiplier)
            end
        end
    end

    return {Name = GameString('sLevel', 'Level'), Profile = true, Description = table.concat(lines, '\n')}
end

function Stats:FactionTooltip(faction, rank, expelled)
    local lines = {faction.Ranks[rank + 1] or ''}
    local nextRank = faction.Ranks[rank + 2]
    local requirement = faction.RankRequirements[rank + 2]

    if expelled then
        lines = {GameString('sExpelled', 'Expelled')}
    elseif requirement and nextRank and nextRank ~= '' then
        table.insert(lines, GameString('sNextRank', 'Next Rank') .. ' ' .. nextRank)

        for index, id in faction.Attributes do
            table.insert(lines, (self.Names[id] or id) .. ': ' .. requirement['Attribute' .. index])
        end

        local skills = {}

        for _, id in faction.Skills do
            if self.Names[id] then
                table.insert(skills, self.Names[id])
            end
        end

        table.insert(lines, GameString('sFavoriteSkills', 'Favorite Skills'))
        table.insert(lines, table.concat(skills, ', '))
        table.insert(lines, GameString('sNeedOneSkill', 'One skill at') .. ' ' .. requirement.PrimarySkill)
        table.insert(lines, GameString('sNeedTwoSkills', 'Two skills at') .. ' ' .. requirement.FavouredSkill)
    end

    return {Profile = true, Name = faction.Name, Description = table.concat(lines, '\n')}
end

function Stats:BuildGroups(character, ranks, expelled)
    if self.Rows then
        self.Tooltip:Hide()
        self.Rows:Destroy()
    end

    local rows = Layout.Column(self.Scroll.Content, 0, UI.Insets.new(0, 0, 4, 0))
    rows.Size = LayoutVector.new(1, 0, 0, 0)
    rows.FitHeightToContent = true
    self.Rows = rows

    local race = Records.Races:Get(character.RaceId or '')
    local class = character.CustomClass or Records.Classes:Get(character.ClassId or '')

    self.Race.Text = if race then race.Name else character.RaceId or ''
    self.Class.Text = if class then class.Name else character.ClassId or ''
    self.RaceInfo = {Profile = true, Name = self.Race.Text, Description = if race then race.Description else ''}
    self.ClassInfo = {Profile = true, Name = self.Class.Text, Description = if class then class.Description else ''}

    local remaining = {}

    for _, entry in self.Skills do
        remaining[entry.Id] = entry
    end

    for _, group in {'Major', 'Minor', 'Misc'} do
        PanelLayout.Group(rows, GameString('sSkillClass' .. group, group .. ' Skills'), group ~= 'Major')
        local ids = if group == 'Misc' then self.Skills else (class and class[group .. 'Skills']) or {}

        for _, value in ids do
            local id = if group == 'Misc' then value.Id else value

            if remaining[id] then
                self:CreateStat(rows, remaining[id], true)
                remaining[id] = nil
            end
        end
    end

    local first = true

    for id, rank in ranks do
        local faction = Records.Factions:Get(id)

        if faction and bit32.band(faction.Flags, 1) == 0 then
            if first then
                PanelLayout.Group(rows, GameString('sFaction', 'Faction'), true)
                first = false
            end

            local row = PanelLayout.Row(rows, 10)
            PanelLayout.Label(row, faction.Name)
            self.Tooltip:Bind(row, {self:FactionTooltip(faction, rank, expelled[id])}, 1)
        end
    end

    for _, sign in CharacterService:GetBirthSigns() do
        if sign.Id == character.BirthSignId then
            PanelLayout.Group(rows, GameString('sBirthSign', 'Sign'), true)
            local row = PanelLayout.Row(rows, 10)

            PanelLayout.Label(row, sign.Name)
            sign.Profile = true
            self.Tooltip:Bind(row, {sign}, 1)
            break
        end
    end

    self.Reputation = self:CreateField(rows, GameString('sReputation', 'Reputation'), function()
        return {Help = GameString('sSkillsMenuReputationHelp', '')}
    end)
    self.Bounty = self:CreateField(rows, GameString('sBounty', 'Bounty'), function()
        return {Help = GameString('sSkillsMenuBountyHelp', '')}
    end)
end

function Stats:Update(actor, dt)
    self.RefreshIn = (self.RefreshIn or 0) - (dt or 1)

    if self.RefreshIn > 0 and self.Actor == actor and self.Revision == actor.Revision then
        return
    end

    self.Actor = actor
    self.Revision = actor.Revision
    self.RefreshIn = 0.2
    self.Window.Heading.Text = actor.Name
    self.Character = actor.Morrowind

    if not self.Character then
        return
    end

    self.Stats = self.Character.Stats

    local ranks = self.Character.FactionRanks or {}
    local expelled = self.Character.Expelled or {}
    local identity = {self.Character.ClassId or '', self.Character.RaceId or '', self.Character.BirthSignId or ''}

    for id, rank in ranks do
        table.insert(identity, id .. rank .. tostring(expelled[id]))
    end

    local key = table.concat(identity, '/')

    if self.Key ~= key then
        self.Key = key
        self:BuildGroups(self.Character, ranks, expelled)
    end

    self.Level.Text = tostring(self.Stats.Level or 1)
    self.Bounty.Text = tostring(self.Character.Bounty or 0)
    self.Reputation.Text = tostring(self.Character.Reputation or 0)

    for id, bar in self.Bars do
        local vital = self.Stats[id]
        bar:SetValue(math.floor(vital.Current or 0), math.floor(vital.Maximum or 0))
    end

    for id, value in self.Values do
        local stat = if value.Skill then self.Stats.Skills[id] else self.Stats.Attributes[id]

        if stat and stat.Modified and stat.Base then
            value.Field.Text = tostring(math.floor(stat.Modified))
            value.Field.TextColor = if stat.Modified > stat.Base then increased
                elseif stat.Modified < stat.Base then decreased
                else UI.Morrowind.Constants.TextColor
        end
    end
end

return table.freeze(Stats)
