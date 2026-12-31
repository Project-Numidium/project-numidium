local Dialogue = {}

-- Dialogue choices are rebuilt on the authority for every request. A client
-- can name a linked topic but cannot choose the INFO or supply a result fragment.
function Dialogue:Choices(info, speaker)
    local result = {}
    for _, id in info.ChoiceTopicIds or {} do
        local topic = self.Records:GetRecord(id)
        for _, key in (topic and topic.InfoIds or {}) do
            local response = self.Records:GetRecord(key)
            if response and self:Matches(response, speaker) then
                table.insert(result, {Topic = topic, Info = response})
                break
            end
        end
    end
    return result
end

function Dialogue:Say(owner, target, topic)
    local speaker = self.References[owner.Form]
    local dialogue = self.Records:GetRecord(topic.Id)
    if not speaker or not dialogue then
        return nil
    end
    for _, key in dialogue.InfoIds or {} do
        local info = self.Records:GetRecord(key)
        if info and self:Matches(info, speaker) then
            local duration, serial = self.OnSpeech(speaker, target, dialogue, info)
            local playback = {Duration = duration, Started = self.Clock:GetAttribute('Seconds'), Speaker = speaker}
            self.Playback[serial] = playback
            self.Assignment = playback
            -- Apply the INFO result after the calling block has assigned Say's duration.
            table.insert(self.Results, {Owner = speaker, Info = info})
            return duration
        end
    end
end

-- Completion is only a timing hint. The listener can shorten a pending timer
-- within a bounded window but cannot supply a speaker, variable, stage or result.
function Dialogue:Complete(serial)
    local playback = self.Playback[serial]
    if not playback or not playback.Owner then
        return
    end
    local elapsed = self.Clock:GetAttribute('Seconds') - playback.Started
    if elapsed < playback.Duration * 0.25 then
        return
    end
    self.Playback[serial] = nil
    local remaining = self:Read(playback.Owner, playback.Slot)
    local adjustment = math.max(0, playback.Duration - elapsed)
    if remaining > 0 then
        self:Write(playback.Owner, playback.Slot, math.max(0, remaining - adjustment))
    end
end

function Dialogue:OnAssignment(ref, index, value)
    if self.Assignment and self.Assignment.Duration == value then
        for serial, playback in self.Playback do
            if playback.Owner and playback.Owner.Id == ref.Id and playback.Slot == index then
                self.Playback[serial] = nil
            end
        end
        self.Assignment.Owner = ref
        self.Assignment.Slot = index
        self.Assignment = nil
    end
end

function Dialogue:ExpirePlayback()
    local now = self.Clock:GetAttribute('Seconds')
    for serial, playback in self.Playback do
        if now - playback.Started >= playback.Duration then
            self.Playback[serial] = nil
        end
    end
end

return Dialogue
