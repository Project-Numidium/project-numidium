-- Client presentation for Say and SayTo. A speaker owns one stream, including
-- multi-response INFOs. The server controls when conversations advance.
local Services = Numidium.Services
local Sound = Services.SoundService
local Animation = Services.AnimationService
local eyes = Numidium.Vector3.new(0, 0, 112)
-- The stock human TRI lacks a separate Disgust target. Use a middle disposition scowl.
local emotions = {'Anger', 'DispAnger2', 'Fear', 'Sad', 'Happy', 'Surprise'}
local Speech = {}
Speech.__index = Speech

function Speech.new()
    return setmetatable({Channels = {}, Watching = {}, Serial = 0}, Speech)
end

local function Resolve(id)
    return Services.WorldService:GetObjectById(tostring(id))
end

local function Position(id)
    local actor = Resolve(id)
    return actor and actor.Position + eyes
end

function Speech:Stop(id)
    Sound:StopSpeech(tostring(id))
    self.Channels[id] = nil
end

-- Retire just this response on the next update, using the same completion path
-- as natural playback. Other speakers and the rest of this INFO stay queued.
function Speech:Skip(line)
    local channel = self.Channels[line.Speaker]
    if channel and not channel.Current and channel.Queue[1] == line then
        -- The first click can arrive before the queued greeting has started.
        channel.Current = table.remove(channel.Queue, 1)
    end

    if channel and channel.Current == line and not line.Skipped then
        line.Skipped = true
        if line.Audio then
            Sound:StopSpeech(tostring(line.Speaker))
        end
    end
end

function Speech:Clear()
    for id in self.Channels do
        self:Stop(id)
    end
    for id in self.Watching do
        local actor = Resolve(id)
        if actor then
            Animation:SetFacePose(actor)
        end
    end
    table.clear(self.Watching)
end

function Speech:Say(speaker, target, topicId, infoId, finished)
    local records = Services.RecordService
    local topic = records:GetRecord(topicId)
    local info = records:GetRecord(infoId)
    local quest = info and info.QuestId and records:GetRecord(info.QuestId)
    local npc = speaker.Record
    local race = npc and npc.RaceId and records:GetRecord(npc.RaceId)

    if not topic or not quest or not race then
        return
    end
    local voiceId = if npc.IsFemale then race.FemaleVoiceRaceId else race.MaleVoiceRaceId
    if voiceId and voiceId ~= '' then
        race = records:GetRecord(voiceId) or race
    end
    local sex = if npc.IsFemale then 'f' else 'm'
    local prefix = string.lower(race.Name .. '/' .. sex .. '/' .. quest.EditorId .. '_' .. topic.EditorId)
    self:Enqueue(tonumber(speaker.Id), target, infoId, prefix, finished)
end

function Speech:Enqueue(id, target, infoId, prefix, finished)
    local key = if type(infoId) == 'number' then string.format('oblivion.esm:0x%x', infoId) else infoId
    local plugin, hex = key:match('^(.+):0x(%x+)$')
    local info = Services.RecordService:GetRecord(key)
    if not info or not info.Responses then
        return
    end

    local channel = self.Channels[id] or {Queue = {}}
    self.Channels[id] = channel
    for index, text in info.Responses do
        local number = if info.ResponseNumbers then info.ResponseNumbers[index] else index
        local emotion = info.ResponseEmotions and info.ResponseEmotions[index]
        local strength = info.ResponseIntensities and info.ResponseIntensities[index]
        local path = string.format('voice/%s/%s_%08x_%d', plugin, prefix, tonumber(hex, 16), number)

        table.insert(channel.Queue, {
            Text = text, Path = path .. '.mp3', Lip = 'sound/' .. path .. '.lip',
            Expression = emotions[emotion], Strength = math.clamp((strength or 0) / 100, 0, 1),
            Speaker = id, Target = target, Time = 0,
            Finished = if index == #info.Responses then finished else nil,
        })
    end
end

function Speech:Update(dt, targets)
    local newest, looking = nil, {}
    local captions = {}

    for id, channel in self.Channels do
        local line = channel.Current
        local position = Position(id)
        local key = tostring(id)

        if line then
            if line.Skipped then
                line.Time = nil
            elseif line.Audio and position then
                line.Time = Sound:UpdateSpeech(key, position)
            else
                line.Time = if line.Time + dt < math.max(1.5, #line.Text / 16) then line.Time + dt else nil
            end

            if not line.Time then
                if line.Finished then
                    line.Finished()
                end
                channel.Current = nil
            end
        end

        if not channel.Current and #channel.Queue > 0 then
            line = table.remove(channel.Queue, 1)
            channel.Current = line
            self.Serial += 1
            line.Serial = self.Serial
            line.Audio = position and Sound:PlaySpeech(key, line.Path, position, 480, 3000)
        end

        line = channel.Current
        if line then
            if line.Target then
                looking[id] = line.Target
            end
            if not newest or line.Serial > newest.Serial then
                newest = line
            end
            table.insert(captions, line)
        else
            self:Stop(id)
        end
    end

    for id, target in targets do
        looking[id] = looking[id] or target
    end
    for id, channel in self.Channels do
        local target = channel.Current.Target
        if target and type(target) == 'number' and not self.Channels[target] then
            looking[target] = id
        end
        looking[id] = looking[id] or false
    end
    for id in self.Watching do
        local actor = Resolve(id)
        if looking[id] == nil and actor then
            Animation:SetFacePose(actor)
        end
    end
    for id, target in looking do
        local actor = Resolve(id)
        local line = self.Channels[id] and self.Channels[id].Current
        local point = if target then Position(target) else nil

        if actor then
            if line then
                Animation:SetFacePose(actor, point, line.Lip, line.Time, line.Expression, line.Strength)
            else
                Animation:SetFacePose(actor, point)
            end
        end
    end
    self.Watching = looking
    table.sort(captions, function(a, b) return a.Serial < b.Serial end)

    local text = {}
    for _, line in captions do
        table.insert(text, line.Text)
    end
    return newest, table.concat(text, '\n')
end

return Speech
