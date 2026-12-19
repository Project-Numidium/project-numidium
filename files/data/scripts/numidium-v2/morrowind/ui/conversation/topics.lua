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
local topicColors = {Specific = Text.Specific, Exhausted = Text.Exhausted, Available = Text.Normal}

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
end

function Topics:AddServices(page)
    local services = {Persuasion = page.Data.Persuasion}

    for index = 1, page.Data.Services do
        services[page.Options[index]] = index
    end

    services.Barter = services.Buy or services.Sell

    for _, definition in ipairs(serviceOrder) do
        local name, key = definition.Name, definition.Key
        local index = services[name]

        if index then
            self:AddButton(L10NService:GetGameString(key, name), Text.Normal, function()
                if name == 'Barter' and services.Buy and services.Sell then
                    self.Expanded = not self.Expanded
                    self:Refresh(page)
                else
                    self.Select(index)
                end
            end)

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
    if page.Data.Answering or page.Data.Finished then
        if self.Rows then
            self.Rows.Enabled = false
        end

        return
    end

    if self.Rows then
        self.Rows:Destroy()
    end

    self.Rows = Layout.Column(self.Scroll.Content, 7)
    self.Rows.Size = LayoutVector.new(1, 0, 0, 0)
    self.Rows.FitHeightToContent = true
    self.Links = {}

    self:AddServices(page)

    for index, topic in ipairs(page.Options) do
        local state = page.Data['Topic' .. index]

        if state then
            self.Links[topic] = index
            self:AddButton(topic, topicColors[state], function() self.Select(index) end)
        end
    end
end

return table.freeze(Topics)
