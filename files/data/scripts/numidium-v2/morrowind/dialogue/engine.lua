local catalog, Conditions, Journal = ...
Conditions.History = Journal
local State = Conditions.State

local Engine = {}
Engine.__index = Engine
Engine.Journal = Journal
Engine.FactionNames = State.FactionNames
Engine.Reputation = State.Reputation

local serviceIds = { Barter = 1, Repair = 2, Spells = 3, Train = 4, Travel = 5, Spellmaking = 6, Enchant = 7 }
local topics = {}
local greetings = {}
local voices = {}
local persuasion = {}
local categories = { [0] = topics, [1] = voices, [3] = persuasion }

-- Keep INFO order even where a speaker-specific response and a generic one interleave.
for _, dialogue in catalog or {} do
    if dialogue.Type == 0 or dialogue.Type == 4 then
        Journal.Register(dialogue)
    end

    local category = categories[dialogue.Type]

    if dialogue.Type == 2 then
        table.insert(greetings, dialogue)
    elseif category then
        category[string.lower(dialogue.Name)] = dialogue
    end
end

function Engine.RegisterCommands(service, bridge)
    State.RegisterCommands(service, bridge)
end

function Engine.new(actor, speaker)
    local self = setmetatable({}, Engine)
    self.Actor = actor
    self.Speaker = speaker
    self.TalkedTo = State.Load(actor, 'MWSpeakers')[speaker.Id] == true

    return self
end

function Engine:Context(disposition, answer, roll)
    local context = Conditions.new(self.Actor, self.Speaker)
    context.TalkedTo = self.TalkedTo
    context.Disposition = disposition or context:GetDisposition()
    context.Answer = answer
    context.Roll = roll

    return context
end

function Engine:Find(context, dialogue, allowRefusal)
    if not dialogue then
        return nil
    end

    local refused = false

    for _, reference in dialogue.Infos do
        local info = Conditions.Resolve(reference)

        if info and context:Matches(info) then
            if context:MeetsDisposition(info) then
                return info
            end

            refused = true
        end
    end

    if refused and allowRefusal then
        -- The refusal belongs to its own dialogue, not to the requested topic.
        local refusal = self:Find(context, persuasion['info refusal'], false)
        return refusal, true
    end

    return nil
end

function Engine:Select(context, topic)
    if topic ~= '' then
        local id = string.lower(topic)
        return self:Find(context, topics[id] or persuasion[id], true)
    end

    -- A Choice in a greeting continues the original DIAL even when its result
    -- changed the conditions that determined the first greeting.
    if context.Answer and self.Greeting then
        return self:Find(context, self.Greeting, true)
    end

    for _, greeting in greetings do
        local info = self:Find(context, greeting, false)

        if info then
            self.Greeting = greeting
            return info
        end
    end

    return nil
end

function Engine:Refusal(disposition, service)
    local context = self:Context(disposition, serviceIds[service])
    context.ServiceRefusal = true

    return self:Find(context, persuasion['service refusal'], false)
end

function Engine:Format(info)
    if State.Bridge then
        return State.Bridge.Format(self.Actor, self.Speaker, info.Response)
    end

    return info.Response
end

function Engine:Read(topic, info, isRefusal)
    if not info then
        return nil
    end

    -- Expand substitutions against the state before the result script runs.
    local text = self:Format(info)

    if not text or #text > 2048 then
        return nil
    end

    local entry = not isRefusal and topics[string.lower(topic)]
    if entry and info.RecordId ~= '' then
        Journal.Response(self.Actor, entry.Name, info.RecordId, self.Speaker.Name, text)
        self.LastTopic = entry.Name
    else
        self.LastTopic = nil
    end

    if info.ResultScript ~= '' and not State.Bridge.Execute(self.Actor, self.Speaker, info.ResultScript) then
        -- A failed result script must not erase the response or mark it as exhausted.
        return text
    end

    State.Remember(self.Actor, 'MWSpeakers', self.Speaker.Id)

    if self.LastTopic and info.RecordId ~= '' then
        State.Remember(self.Actor, 'MWResponses', info.RecordId)
    end

    return text
end

function Engine:Available(disposition, response, keywords)
    local context = self:Context(disposition)
    local known = State.Load(self.Actor, 'MWTopics')
    local read = State.Load(self.Actor, 'MWResponses')
    local responses = {}

    -- Evaluate only known topics and keywords present in the transcript. In particular,
    -- never execute an INFO result while computing the available or exhausted state.
    local checked = {}

    local function ResolveTopic(id)
        local topic = topics[id]

        if not topic or checked[id] then
            return
        end

        checked[id] = true
        local info, isRefusal = self:Find(context, topic, true)

        if info then
            responses[topic.Name] = {
                Text = info.Response,
                Specific = info.ActorId ~= '',
                Known = known[id] == true,
                Read = not isRefusal and (read[info.RecordId] == true
                    or Journal.HasResponse(self.Actor, topic.Name, info.RecordId)),
            }
        end
    end

    local function ResolveLinks(text)
        local folded = string.lower(text)

        for id in topics do
            if not checked[id] and string.find(folded, id, 1, true) then
                ResolveTopic(id)
            end
        end
    end

    for id in known do
        ResolveTopic(id)
    end

    ResolveLinks(response)

    local previews = {}

    for _, info in responses do
        if info.Read then
            table.insert(previews, keywords.Normalize(info.Text))
        end
    end

    ResolveLinks(table.concat(previews, '\n'))
    return responses
end

function Engine.LearnTopic(actor, topic)
    State.Remember(actor, 'MWTopics', string.lower(topic))
end

function Engine.SelectVoice(speaker, actor, topic, roll)
    local dialogue = voices[string.lower(topic)]

    if not dialogue or not speaker.Morrowind then
        return nil
    end

    local session = Engine.new(actor, speaker)
    local context = session:Context(nil, nil, roll)
    local info = session:Find(context, dialogue, false)

    if not info then
        return nil
    end

    local subtitle = session:Format(info)

    if State.Bridge and info.ResultScript ~= '' then
        State.Bridge.Execute(actor, speaker, info.ResultScript)
    end

    return info.Sound, subtitle
end

return Engine
