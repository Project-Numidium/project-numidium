local Engine, Commerce, Crime, Keywords, Persuasion, InteractionService = ...
local ScriptService
local handlers = {}
local activationRules = {}
local conversations = setmetatable({}, { __mode = 'k' })

local Dialogue = {}
Dialogue.__index = Dialogue

InteractionService.InteractionEnded:Connect(function(player, targetId)
    if player.IsValid and player.Actor then
        Crime:FinishSentence(player, targetId)
    end
end)

-- This applies both when a conversation opens and while its choices are pending.
-- A civilian fighting back must not prevent a pursuing guard from making an arrest.
function Dialogue.CanInteract(actor, target)
    if target:IsA('Door') then
        return true
    end

    -- StartCombat can precede Goodbye in the same result script. Keep the
    -- closing response available only to the player already in this dialogue.
    local conversation = conversations[actor]

    if conversation and conversation.Target == target and conversation.Finished
        and target:GetAttribute('ConversationTarget') == actor.Id then
        return true
    end

    local pursuit = Crime.Pursuits[target]

    if target:GetAttribute('InCombat') or (pursuit and pursuit ~= actor) then
        return false
    end

    if Crime:WantsArrest(target, actor) and not Crime:IsArresting(target, actor) then
        return false
    end

    return not actor:GetAttribute('InCombat') or Crime:IsArresting(target, actor)
end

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

function Dialogue.RegisterCommands(service, bridge)
    Engine.RegisterCommands(service, bridge)
    ScriptService = service

    service:RegisterCommand('AddTopic', function(context, topic)
        Engine.LearnTopic(context.Actor, topic)
    end)

    service:RegisterCommand('ClearInfoActor', function(context)
        local conversation = conversations[context.Actor]
        if conversation and conversation.Target == context.Target and conversation.Engine.LastTopic then
            Engine.Journal.Clear(context.Actor, conversation.Engine.LastTopic, conversation.Target.Name)
            conversation.Engine.LastTopic = nil
        end
    end)

    service:RegisterCommand('FillJournal', function(context)
        Engine.Journal.Fill(context.Actor)
    end)
    service:RegisterCommand('SetJournalIndex', Engine.Journal.SetIndex)
    service:RegisterFunction('GetJournalIndex', Engine.Journal.GetIndex)

    service:RegisterCommand('Journal', function(context, id, index)
        if not Engine.Journal.Add(context, id, index) then
            return
        end

        local conversation = conversations[context.Actor]

        if conversation and conversation.Reading then
            conversation.JournalUpdated = true
        else
            context:Prompt('Message', '#{sJournalEntry}')
        end
    end)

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

    service:RegisterCommand('GoToJail', function(context)
        local conversation = conversations[context.Actor]
        local speaker = conversation and conversation.Reading and conversation.Target

        -- A standalone script has no closing response to wait for.
        Crime:GoToJail(context.Actor, if speaker then speaker.Id else nil)
    end)

    service:RegisterCommand('Goodbye', function(context)
        local conversation = conversations[context.Actor]
        if conversation and conversation.Target == context.Owner then
            conversation.Finished = true
        end
    end)

    return Engine.FactionNames, {
        GetJournal = Engine.Journal.GetIndex,
        SetJournal = Engine.Journal.SetIndex,
        AddTopic = function(context, topic) Engine.LearnTopic(context.Actor, topic) end,
    }
end

function Dialogue.new(actor, target)
    local self = setmetatable({}, Dialogue)
    self.Engine = Engine.new(actor, target)
    self.Trade = Commerce.new(actor, target)
    self.Target = target
    self.Actor = actor
    self.Companion = target:GetAttribute('Companion') == true
        or (ScriptService and (ScriptService:GetObjectLocal(actor, target, 'companion') or 0) ~= 0)

    return self
end

function Dialogue:RefreshTopics(response)
    self.Responses = self.Engine:Available(self.Trade.Disposition, response, Keywords)

    for _, match in ipairs(Keywords.Find(response, self.Responses)) do
        local info = self.Responses[match.Topic]

        if not info.Known then
            Engine.LearnTopic(self.Actor, match.Topic)
            info.Known = true
        end
    end

    self.Topics = {}

    for name, info in pairs(self.Responses) do
        if info.Known then
            table.insert(self.Topics, name)
        end
    end

    table.sort(self.Topics, function(left, right)
        return string.lower(left) < string.lower(right)
    end)
end

function Dialogue:TopicState(info)
    if info.Read then
        -- A familiar answer can lead to something new with a different speaker.
        for _, match in ipairs(Keywords.Find(Keywords.Normalize(info.Text), self.Responses)) do
            if not self.Responses[match.Topic].Known then
                return 'Normal'
            end
        end

        return 'Read'
    end

    return if info.Specific then 'Unique' else 'Normal'
end

function Dialogue:ReadResponse(topic, answer, selectedInfo, persuasion)
    local canPay, canTurnIn = Crime:PrepareDialogue(self.Actor)

    -- Guard greetings test the player's funds. Their choice results assume
    -- the offered fine is still affordable when the answer arrives.
    if answer and Crime:IsArresting(self.Target, self.Actor)
        and (self.CanPay ~= canPay or self.CanTurnIn ~= canTurnIn) then
        topic = ''
        answer = nil
    end

    self.CanPay = canPay
    self.CanTurnIn = canTurnIn

    local isRefusal = false

    if not selectedInfo then
        local context = self.Engine:Context(self.Trade.Disposition, answer)
        selectedInfo, isRefusal = self.Engine:Select(context, topic)
    end

    self.Topic = topic
    self.Choices = {}
    self.Answers = {}
    self.JournalUpdated = false
    self.Heading = if answer then '' else topic

    self.Reading = true
    local selected = self.Engine:Read(topic, selectedInfo, isRefusal)
    self.Reading = false

    if not selected and topic == '' and #self.Trade.Services == 0 then
        return nil
    end

    local response = if selected then Keywords.Normalize(selected) elseif persuasion then '' else self.Target.Name

    -- Results can change disposition, inventory, locals, known topics and quest stages.
    self.Trade:RefreshDisposition()

    if persuasion and self.Finished and self.Engine:Context(self.Trade.Disposition):ShouldAttack() then
        Crime.Combat.AI.Targets:Provoke(self.Target, self.Actor)
    end

    self:RefreshTopics(response)
    return self:ShowTopics(response)
end

function Dialogue:BuildSidebar(data)
    self.Options = table.clone(self.Trade.Services)
    data.Services = #self.Options
    self.PersuadeIndex = nil

    -- Keep the 63 topic styles in one 512-byte field so the captions and
    -- controls on a choice page fit within the 96-field metadata limit.
    local styles = {}

    for _, name in ipairs(self.Topics) do
        if #self.Options == 63 then
            break
        end

        table.insert(self.Options, name)
        table.insert(styles, self:TopicState(self.Responses[name]))
    end

    data.TopicStyles = table.concat(styles, ',')

    if self.Target:IsA('NPC') then
        self.PersuadeIndex = #self.Options + 1
        data.Persuasion = self.PersuadeIndex
        table.insert(self.Options, 'Persuasion')
    end
end

function Dialogue:ShowTopics(response)
    local data = {
        Dialogue = true,
        Companion = self.Companion,
        Heading = self.Heading or '',
        JournalUpdated = self.JournalUpdated,
        Disposition = self.Trade.Disposition,
        Finished = self.Finished == true,
        CanClose = #self.Choices == 0 or self.Finished == true,
    }

    self.Heading = nil
    self.JournalUpdated = false
    self:BuildSidebar(data)

    -- Answers are the only valid choice indices. A greeting can start with
    -- a question, so the client may have no earlier sidebar to display.
    if self.Finished or #self.Choices > 0 then
        for index, caption in ipairs(self.Options) do
            data['Sidebar' .. index] = caption
        end
    end

    if self.Finished then
        return response, {'Goodbye'}, data
    elseif #self.Choices > 0 then
        data.Answering = true
        return response, self.Choices, data
    end

    return response or '', self.Options, data
end

function Dialogue:Choose(index, textInput, fields)
    if self.Finished then
        return nil
    end

    if #self.Choices > 0 then
        if self.Answers[index] then
            return self:ReadResponse(self.Topic, self.Answers[index])
        end

        return nil
    end

    if self.Persuading then
        self.Persuading = false
        local outcome = Persuasion.Attempt(self.Trade, index, Engine.Reputation)

        if not outcome then
            return self:ShowTopics()
        end

        return self:ReadResponse(outcome, nil, nil, true)
    end

    local barter = self.Trade.Barter

    if barter then
        local result, options, data = barter:Choose(index, textInput)

        if options then
            return result, options, data
        end

        self.Trade.Barter = nil
        self.Finished = barter.Confiscated
        self:RefreshTopics('')
        local text, topics, page = self:ShowTopics(result)

        page.Traded = barter.Accepted
        return text, topics, page
    end

    if self.Trade.Action then
        local text, options, data = self.Trade:Choose(index, fields)

        if not options and (self.Trade.Action == 'Travel' or self.Trade.Action == 'Train') then
            return nil
        end

        if self.Trade.Confiscated then
            self.Finished = true
            return text, {'Goodbye'}
        end

        if not options then
            self:RefreshTopics(text or '')

            local response, topics, page = self:ShowTopics(text)
            page.SpellCreated = data and data.SpellCreated
            return response, topics, page
        end

        return text, options, data
    end

    if index == self.PersuadeIndex then
        self.Persuading = true
        return Persuasion.Open(self.Actor)
    end

    local service = self.Trade.Services[index]

    if service then
        local refusal = self.Engine:Refusal(self.Trade.Disposition, service)

        if refusal then
            return self:ReadResponse('Service Refusal', nil, refusal)
        end

        return self.Trade:ListOffers(service)
    end

    return self:ReadResponse(self.Options[index])
end

function Dialogue.Interact(actor, target, choice, textInput, fields)
    if choice > 0 and target == actor.Inventory then
        local craft = conversations[actor]

        if craft and craft.Choose and not craft.Vendor and craft.Actor == actor then
            return craft:Choose(choice, fields)
        end

        return nil
    end

    if target:IsA('Item') then
        if choice == -1 then
            local craft = Commerce.UseTool(actor, target)
            conversations[actor] = craft

            if craft.Action == 'Alchemy' then
                return craft:BrewingPage()
            elseif craft.Action == 'Repair' then
                return craft:RepairPage()
            end

            return craft:GemPage()
        end

        local craft = conversations[actor]

        if craft and craft.Tool == target then
            return craft:Choose(choice, fields)
        end

        return nil
    end

    if Crime:IsArresting(target, actor) and not Crime.ScriptService then
        return Crime:Arrest(actor, target, choice)
    end

    local record = target.Record
    local handler = record and handlers[string.lower(record.RecordId)]

    if handler then
        return handler(actor, target, choice, textInput, fields)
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
        return conversation:Choose(choice, textInput, fields)
    end

    return nil
end

return Dialogue.RegisterHandler, Dialogue.Interact, Dialogue.RegisterCommands,
    Dialogue.RegisterActivationRule, Dialogue.CanActivate, Engine.SelectVoice, Dialogue.CanInteract
