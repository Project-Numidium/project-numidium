local Dialogue = {}

function Dialogue:CanTalk(player, speaker)
    local npc = speaker and speaker.Object
    if not npc or not npc.IsValid or not player or not player.Parent or npc.Parent ~= player.Parent then
        return false
    end
    return npc:IsA('NPC') and not npc.Combat.IsInCombat and not npc.IsDisabled
        and not npc.Life.IsDead and not npc.Life.IsKnockedDown and not player.Life.IsDead
end

-- GREETING contains thousands of responses. Group them once by quest in authored
-- order, then check running state and conditions afresh for each listener.
function Dialogue:Opening(name, speaker, listener)
    local topic = self.Records:GetByEditorId('DIAL', name)
    if not topic or not self:Matches(topic, speaker, nil, nil, listener) then
        return nil
    end

    self.Openings = self.Openings or {}
    local openings = self.Openings[name]
    if not openings then
        openings = {}
        self.Openings[name] = openings
        local groups = {}
        for index, id in topic.InfoIds or {} do
            local info = self.Records:GetRecord(id)
            local key = info and info.QuestId
            if not key then
                continue
            end

            local group = groups[key]
            if not group then
                local record = self.Records:GetRecord(key)
                if not record then
                    continue
                end

                group = {Quest = record, Priority = record.Priority or 0, Order = index, InfoIds = {}}
                groups[key] = group
                table.insert(openings, group)
            end
            table.insert(group.InfoIds, id)
        end
        table.sort(openings, function(a, b)
            return a.Priority > b.Priority or (a.Priority == b.Priority and a.Order < b.Order)
        end)
    end

    for _, group in openings do
        local quest = group.Quest
        if self:IsRunning(quest) then
            local info = self:Response(group, speaker, nil, listener, nil, listener ~= nil)
            if info and info.Responses then
                return info, topic
            end
        end
    end
end

function Dialogue:Greeting(speaker)
    local info = self:Opening('GREETING', speaker)
    return info
end

-- DIAL records can be shared by several quests. Test the quest associated with
-- each INFO, never an arbitrary quest from the topic's list.
function Dialogue:Response(topic, speaker, questId, listener, previous, exchange)
    if not topic or not self:Matches(topic, speaker, nil, nil, listener) then
        return nil
    end

    local allowed = {}
    for _, key in topic.InfoIds or {} do
        local info = self.Records:GetRecord(key)
        if not info or (questId and info.QuestId ~= questId) then
            continue
        end

        if exchange and info.PreviousTopicIds and (not previous or not table.find(info.PreviousTopicIds, previous)) then
            continue
        end

        local id = info.QuestId
        if id and allowed[id] == nil then
            local quest = self.Records:GetRecord(id)
            allowed[id] = quest ~= nil and (not exchange or self:IsRunning(quest))
                and self:Matches(quest, speaker, nil, nil, listener)
        end

        if (not id or allowed[id]) and self:Matches(info, speaker, nil, nil, listener) then
            return info
        end
    end
    return nil
end

-- Resolve against current conditions again on submission. Only the topic ID
-- comes from the client. A different winning INFO makes a known topic new.
function Dialogue:Choices(info, speaker)
    local result = {}
    for _, id in info.ChoiceTopicIds or {} do
        local topic = self.Records:GetRecord(id)
        local response = self:Response(topic, speaker)
        if response then
            local heard = self.Pages:Get('CharacterWorld', self.Player, 'OBHeard', response.RecordId)
            table.insert(result, {Topic = topic, Info = response, Heard = heard == true})
        end
    end
    return result
end

function Dialogue:Say(owner, target, topic)
    local speaker = self.References[owner.Form]
    local dialogue = self.Records:GetRecord(topic.Id)
    local info = speaker and self:Response(dialogue, speaker, nil, target and (self:Resolve(target.Form) or target))
    if not info then
        return nil
    end

    local duration, serial = self.OnSpeech(speaker, target, dialogue, info)
    local playback = {Duration = duration, Started = self.Clock:GetAttribute('Seconds'), Speaker = speaker}
    playback.Recipient = self.Player
    playback.Listener = target and target.Form
    self.Playback[serial] = playback
    self.Assignment = playback
    -- Apply the INFO result after the calling block has assigned Say's duration.
    table.insert(self.Results, {Owner = speaker, Info = info})
    return duration
end

-- NPC exchanges alternate speakers through the outgoing links on each INFO.
-- Only the initiating package advances the exchange, independent of player count.
local function Speak(self, pair, topic, info)
    local duration, serial = self.OnSpeech(pair.Speaker, pair.Listener, topic, info)
    pair.Topic = topic
    pair.Info = info
    pair.Seen[info.RecordId] = true
    self.Playback[serial] = {
        Speaker = pair.Speaker, Started = self.Clock:GetAttribute('Seconds'), Duration = duration,
        Recipient = self.Player, Pair = pair,
    }
    pair.Serial = serial
    pair.Speaker.Pair = pair
    pair.Listener.Pair = pair
end

local function Available(self, speaker, listener)
    return speaker.Object.IsValid and listener.Object.IsValid
        and not speaker.Object.AI.IsUnconscious and not listener.Object.AI.IsUnconscious
        and not speaker.Conversation and not listener.Conversation
        and self:CanTalk(listener.Object, speaker) and self:CanTalk(speaker.Object, listener)
end

function Dialogue:AwaitExchange(owner, listener)
    if owner.Pair or listener.Pair or not Available(self, owner, listener)
        or self:InExchange(listener) or self:InExchange(owner) then
        return true
    end

    local info, topic = self:Opening('HELLO', owner, listener)
    if not info then
        return false
    end

    local pair = {Owner = owner, Speaker = owner, Listener = listener, Seen = {}}
    Speak(self, pair, topic, info)
    return true
end

local function EndExchange(self, pair)
    self.Playback[pair.Serial] = nil
    pair.Speaker.Pair = nil
    pair.Listener.Pair = nil
end

function Dialogue:UpdateExchange(owner)
    local pair = owner.Pair
    if not pair or owner ~= pair.Owner then
        return false
    end

    local speaker, listener = pair.Speaker, pair.Listener
    local playback = self.Playback[pair.Serial]

    if not playback or not playback.Finished then
        return false
    end

    EndExchange(self, pair)
    self:Dispatch(speaker, self.Event.Result, nil, pair.Info)
    if Available(self, speaker, listener) and not bit32.btest(pair.Info.ResponseFlags or 0, 1) then
        for _, id in pair.Info.ChoiceTopicIds or {} do
            local topic = self.Records:GetRecord(id)
            local info = self:Response(topic, listener, nil, speaker, pair.Topic.RecordId, true)
            if info and info.Responses and not pair.Seen[info.RecordId] then
                pair.Speaker, pair.Listener = listener, speaker
                Speak(self, pair, topic, info)
                return false
            end
        end
    end

    return true
end

-- A travel fragment can replace the variables driving an exchange. Let
-- the current speakers finish before reporting arrival. Other actors and
-- movement continue independently, including during unrelated dialogue.
function Dialogue:InExchange(actor)
    local now = self.Clock:GetAttribute('Seconds')
    local exchange = actor.Exchange
    if not exchange then
        return false
    end
    -- INFO fragments can extend the script timer past the audio clip.
    -- Keep its slot through the hand-off to the next GameMode callback.
    if now <= exchange.Expires and self:Read(exchange.Owner, exchange.Slot) > 0 then
        exchange.LastActive = now
        return true
    end
    if now - exchange.LastActive <= 0.15 then
        return true
    end
    actor.Exchange = nil
    return false
end

-- Completion is only a timing hint. The listener can shorten a pending timer
-- within a bounded window but cannot supply a speaker, variable, stage or result.
function Dialogue:Complete(serial, recipient)
    local playback = self.Playback[serial]
    if not playback or playback.Recipient ~= recipient or not (playback.Owner or playback.Pair) then
        return
    end
    local elapsed = self.Clock:GetAttribute('Seconds') - playback.Started
    if elapsed < playback.Duration * 0.25 then
        return
    end
    if playback.Pair then
        playback.Finished = true
        return
    end

    self.Playback[serial] = nil
    local remaining = self:Read(playback.Owner, playback.Slot)
    local adjustment = math.max(0, playback.Duration - elapsed)
    if remaining > 0 then
        self:Write(playback.Owner, playback.Slot, math.max(0, remaining - adjustment))
    end
end

function Dialogue:TrackSpeech(ref, index, value)
    if self.Assignment and self.Assignment.Duration == value then
        for serial, playback in self.Playback do
            if playback.Owner and playback.Owner.Id == ref.Id and playback.Slot == index then
                self.Playback[serial] = nil
            end
        end
        local playback = self.Assignment
        local exchange = {
            Owner = ref, Slot = index, LastActive = playback.Started,
            Expires = playback.Started + playback.Duration + 5,
        }
        playback.Speaker.Exchange = exchange
        local listener = playback.Listener and self.References[playback.Listener]
        if listener then
            listener.Exchange = exchange
        end
        self.Assignment.Owner = ref
        self.Assignment.Slot = index
        self.Assignment = nil
    end
end

function Dialogue:ExpirePlayback()
    local now = self.Clock:GetAttribute('Seconds')
    for serial, playback in self.Playback do
        local pair = playback.Pair
        if pair and not Available(self, pair.Speaker, pair.Listener) then
            -- The owner may have died or entered combat and stopped ticking its AI.
            EndExchange(self, pair)
        elseif now - playback.Started >= playback.Duration then
            if pair then
                playback.Finished = true
            else
                self.Playback[serial] = nil
            end
        end
    end
end

return Dialogue
