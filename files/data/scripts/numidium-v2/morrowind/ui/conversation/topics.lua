local UI = Numidium.UI
local LayoutVector = UI.LayoutVector
local L10NService = Numidium.Services.L10NService
local Layout = require('scripts.numidium-v2.ui.layout')
local Text = require('scripts.numidium-v2.morrowind.ui.conversation.text')
local Textures = require('scripts.numidium-v2.morrowind.ui.components.textures')
local Image = require('scripts.numidium-v2.morrowind.ui.components.image')

local serviceOrder = {
    {Name = 'Persuasion', Key = 'sPersuasion'},
    {Name = 'Barter', Key = 'sBarter'},
    {Name = 'Spells', Key = 'sSpells'},
    {Name = 'Travel', Key = 'sTravel'},
    {Name = 'Spellmaking', Key = 'sSpellmakingMenuTitle'},
    {Name = 'Enchant', Key = 'sEnchanting'},
    {Name = 'Train', Key = 'sServiceTrainingTitle'},
    {Name = 'Repair', Key = 'sRepair'},
}
local topicColors = {Unique = Text.Specific, Read = Text.Exhausted, Normal = Text.Normal}

local Topics = {}
Topics.__index = Topics

function Topics.new(scroll, selectTopic)
    local self = setmetatable({}, Topics)
    self.Scroll = scroll
    self.Select = selectTopic
    self.Links = {}

    return self
end

function Topics:AddButton(caption, color, activate)
    local button = Text.Button(self.Rows, caption, color, activate)
    button.Root.Name = 'DialogueTopic'
    button.Root.Size = LayoutVector.new(1, 0, 0, 0)
    button.Root.FitHeightToContent = true
    button.Label.TextWrapped = true
    button.Label.FitHeightToContent = true

    self.Scroll.RevealOnFocus(button.Root)
    return button.Root
end

function Topics:AddServices(page, captions)
    local services = {Persuasion = page.Data.Persuasion}

    for index = 1, page.Data.Services do
        services[captions[index]] = index
    end

    services.Barter = services.Buy or services.Sell

    for _, definition in ipairs(serviceOrder) do
        local name, key = definition.Name, definition.Key
        local index = services[name]

        if index then
            local button = self:AddButton(L10NService:GetGameString(key, name), Text.Normal, function()
                if name == 'Barter' and services.Buy and services.Sell then
                    self.Expanded = not self.Expanded
                    self:Refresh(page)
                else
                    self.Select(index)
                end
            end)

            if name == 'Persuasion' then
                self.Persuasion = button
            end

            if name == 'Barter' and self.Expanded then
                self:AddButton(L10NService:GetGameString('sBuy', 'Buy'), Text.Heading, function() self.Select(services.Buy) end)
                self:AddButton(L10NService:GetGameString('sSell', 'Sell'), Text.Heading, function() self.Select(services.Sell) end)
            end
        end
    end

    if page.Data.Companion then
        Text.Paragraph(self.Rows, L10NService:GetGameString('sCompanionShare', 'Companion Share'), Text.Normal)
    end

    if next(services) or page.Data.Companion then
        local line = Image.new(self.Rows, Textures.BorderTextures.Thin.Top, LayoutVector.new(1, 0, 0, 2), true)
        line.Name = 'ServicesDivider'
    end
end

function Topics:Refresh(page)
    if self.Rows then
        self.Rows:Destroy()
    end

    self.Rows = Layout.Column(self.Scroll.Content, 7)
    self.Rows.Size = LayoutVector.new(1, 0, 0, 0)
    self.Rows.FitHeightToContent = true
    self.Links = {}

    local locked = page.Data.Answering or page.Data.Finished
    local captions = page.Options

    if locked then
        captions = {}

        while page.Data['Sidebar' .. (#captions + 1)] do
            table.insert(captions, page.Data['Sidebar' .. (#captions + 1)])
        end
    end

    self:AddServices(page, captions)

    local styles = string.split(page.Data.TopicStyles, ',')
    local lastTopic = if page.Data.Persuasion then page.Data.Persuasion - 1 else #captions

    for index = page.Data.Services + 1, lastTopic do
        local topic = captions[index]
        local style = styles[index - page.Data.Services]

        self.Links[topic] = index
        self:AddButton(topic, topicColors[style], function() self.Select(index) end)
    end

    self.Rows.Enabled = not locked
end

return table.freeze(Topics)
