local GetResponses, Commerce, Crime = ...
local handlers = {}
local activationRules = {}
local conversations = setmetatable({}, { __mode = 'k' })

local Dialogue = {}
Dialogue.__index = Dialogue

function Dialogue.RegisterActivationRule(_, rule)
    assert(type(rule) == 'function', 'Expected an interaction rule')
    assert(#activationRules < 128, 'Too many interaction rules')
    table.insert(activationRules, rule)
end

function Dialogue.CanActivate(player, target, action, page, speech)
    for _, rule in ipairs(activationRules) do
        local allowed = rule(player, target, action, page, speech)

        if allowed ~= nil then
            assert(type(allowed) == 'boolean', 'An interaction rule must return a boolean or nil')
            return allowed
        end
    end

    -- Morrowind keeps the world usable during speech. A reader, conversation or
    -- prompt requiring an answer takes exclusive input until the player closes it.
    return page == nil
end

function Dialogue.RegisterHandler(_, recordId, handler)
    assert(type(recordId) == 'string' and type(handler) == 'function')
    handlers[string.lower(recordId)] = handler
end

function Dialogue.RegisterCommands(service)
    service:RegisterCommand('Choice', function(context, ...)
        local conversation = conversations[context.Actor]
        if not conversation or conversation.Target ~= context.Owner then
            return
        end

        local args = {...}
        for index = 1, #args, 2 do
            table.insert(conversation.Choices, args[index])
            table.insert(conversation.Answers, args[index + 1] or 1)
        end
    end)

    service:RegisterCommand('Goodbye', function(context)
        local conversation = conversations[context.Actor]
        if conversation and conversation.Target == context.Owner then
            conversation.Finished = true
        end
    end)
end

function Dialogue.new(actor, target)
    local self = setmetatable({}, Dialogue)
    self.Trade = Commerce.new(actor, target)
    self.Target = target
    self.Actor = actor
    self.Topics = {}

    return self
end

function Dialogue:ReadResponse(topic, answer)
    self.Topic = topic
    self.Choices = {}
    self.Answers = {}

    Crime:PrepareDialogue(self.Actor)
    self.Actor:SetAttribute('DialogueChoice', answer)
    self.Responses = GetResponses(self.Target, self.Trade.Disposition, self.Actor, topic)
    self.Actor:SetAttribute('DialogueChoice', nil)

    local response = self.Responses[topic]
    if response and #self.Choices > 0 then
        return response, self.Choices
    end

    if response and self.Finished then
        return response, {'Goodbye'}
    end

    if not response and topic == '' and #self.Trade.Services > 0 then
        response = self.Target.Name
    end

    if not response then
        return nil
    end

    local text = string.lower(response)

    for name in pairs(self.Responses) do
        if name ~= '' and string.find(text, string.lower(name), 1, true) and not table.find(self.Topics, name) then
            table.insert(self.Topics, name)
        end
    end

    table.sort(self.Topics)
    return self:ShowTopics(response)
end

function Dialogue:ShowTopics(response)
    self.Options = table.clone(self.Trade.Services)

    for _, name in self.Topics do
        if #self.Options == 64 then
            break
        end

        if self.Responses[name] then
            table.insert(self.Options, name)
        end
    end

    self.PersuadeIndex = nil

    if self.Target:IsA('NPC') and #self.Options < 64 then
        self.PersuadeIndex = #self.Options + 1
        table.insert(self.Options, 'Persuasion')
    end

    return response or self.Target.Name, self.Options
end

local persuasion = {'Back', 'Admire', 'Intimidate', 'Taunt', 'Bribe 10', 'Bribe 100', 'Bribe 1000'}
local bribePrices = {[5] = 10, [6] = 100, [7] = 1000}

function Dialogue:Choose(index)
    if self.Finished then
        return nil
    end

    if self.Answers[index] then
        return self:ReadResponse(self.Topic, self.Answers[index])
    end

    if self.Persuading then
        self.Persuading = false

        if index == 1 then
            return self:ShowTopics()
        end

        local result = self.Trade:Persuade(persuasion[index], bribePrices[index] or 0)
        self.Responses = GetResponses(self.Target, self.Trade.Disposition, self.Actor)

        return self:ShowTopics(result)
    end

    if self.Trade.Action then
        local text, options = self.Trade:Choose(index)

        if self.Trade.Confiscated then
            self.Finished = true
            return text, {'Goodbye'}
        end

        if not options then
            return self:ShowTopics(text)
        end

        return text, options
    end

    if index == self.PersuadeIndex then
        self.Persuading = true
        return string.format('Disposition %d/100', self.Trade.Disposition), persuasion
    end

    local service = self.Trade.Services[index]

    if service then
        return self.Trade:ListOffers(service)
    end

    return self:ReadResponse(self.Options[index])
end

function Dialogue.Interact(actor, target, choice)
    if target:IsA('Item') then
        if choice == -1 then
            local craft = Commerce.UseTool(actor, target)
            conversations[actor] = craft

            return target.Name, craft.Services
        end

        local craft = conversations[actor]

        if craft and craft.Tool == target then
            return craft:Choose(choice)
        end

        return nil
    end

    if Crime:IsArresting(target, actor) and not Crime.ScriptService then
        return Crime:Arrest(actor, target, choice)
    end

    local record = target.Record
    local handler = record and handlers[string.lower(record.RecordId)]

    if handler then
        return handler(actor, target, choice)
    end

    if not target.Morrowind then
        return nil
    end

    if choice == -1 then
        local conversation = Dialogue.new(actor, target)
        conversations[actor] = conversation

        return conversation:ReadResponse('')
    end

    local conversation = conversations[actor]

    if conversation and conversation.Target == target then
        return conversation:Choose(choice)
    end

    return nil
end

return Dialogue.RegisterHandler, Dialogue.Interact, Dialogue.RegisterCommands,
    Dialogue.RegisterActivationRule, Dialogue.CanActivate
