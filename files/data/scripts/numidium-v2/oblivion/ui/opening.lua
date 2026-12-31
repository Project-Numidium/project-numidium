local Services = Numidium.Services
local UI = Numidium.UI
local LayoutVector = UI.LayoutVector
local Speech = require('scripts.numidium-v2.oblivion.speech')
local Choices = require('scripts.numidium-v2.oblivion.ui.components.choices')
local Theme = require('scripts.numidium-v2.oblivion.ui.theme')
local CharacterCreation = require('scripts.numidium-v2.oblivion.ui.character_creation')
local QuestNotice = require('scripts.numidium-v2.oblivion.ui.quest_notice')
local Appearance = require('scripts.numidium-v2.oblivion.appearance')
local Opening = {}
Opening.__index = Opening

local dreth, captain, glenroy, baurus, emperorId = 0x1fc43, 0x32a15, 0x32a16, 0x32a17, 0x32a18
local speakers = {
    ['oblivion.esm:0x2349f'] = captain,
    ['oblivion.esm:0x23f2a'] = baurus,
    ['oblivion.esm:0x23f2b'] = glenroy,
    ['oblivion.esm:0x23f2e'] = emperorId,
}
local folders = {[captain] = 'imperial/f', [baurus] = 'redguard/m'}
local targets = {
    [1] = captain, [2] = captain, [3] = emperorId, [4] = captain,
    [5] = emperorId, [6] = captain, [7] = emperorId, [8] = glenroy,
    [9] = captain, [10] = glenroy, [12] = captain,
}

-- GetQuestVariable(Charactergen, convCount) and GetIsID select this topic's INFOs.
local function Conversation()
    local topic = Services.RecordService:GetRecord('oblivion.esm:0x32b02')
    local result = {}

    for _, key in (topic and topic.InfoIds or {}) do
        local info = Services.RecordService:GetRecord(key)
        local index, speaker

        for _, condition in (info and info.TES4Conditions or {}) do
            if condition.FunctionId == 79 and condition.FormId == 'oblivion.esm:0x2466e'
                and condition.Parameter2 == 1 and condition.Flags == 0 then
                index = condition.Comparison
            elseif condition.FunctionId == 72 and condition.Flags == 0 and condition.Comparison == 1 then
                speaker = speakers[condition.FormId]
            else
                speaker = nil
                break
            end
        end

        local id = key:match('^oblivion%.esm:0x(%x+)$')
        if index and speaker and id then
            result[index] = {Speaker = speaker, Id = tonumber(id, 16)}
        end
    end
    return result
end

local voices = {
    [0x4f12b] = 'imperial/m/charactergen_chargenvoice',
    [0x24de7] = 'imperial/m/charactergen_chargenvoice',
    [0x32b11] = 'imperial/m/charactergen_chargenvoice',
    [0x2ad84] = 'imperial/m/charactergen_greeting',
    [0x53261] = 'imperial/m/charactergen_cgemperor01',
    [0x2ad13] = 'imperial/m/charactergen_cgemperor02',
    [0x2ad14] = 'imperial/m/charactergen_cgemperor03',
    [0x2ad1b] = 'imperial/m/charactergen_cgemperor04',
    [0x32b12] = 'imperial/f/charactergen_chargenmain',
}
local lines = {
    [15] = {0x24de7},
    [16] = {0x32b11},
    [19] = {0x32b12},
}

-- CharGenTaunt2 uses equality tests on the speaker, the target and Charactergen.tauntCount.
-- Reject unfamiliar conditions instead of letting them become unconditional lines.
local function TauntIndex(conditions, raceId, sex)
    local index
    for _, condition in conditions do
        local fn = condition.FunctionId
        local flags = condition.Flags

        if fn == 79 and flags == 0 and condition.FormId == 'oblivion.esm:0x2466e' and condition.Parameter2 == 6 then
            index = condition.Comparison + 1
        elseif condition.Comparison ~= 1 then
            return nil
        elseif fn == 69 and flags == 2 then
            if condition.FormId ~= raceId then
                return nil
            end
        elseif fn == 70 and flags == 2 then
            if condition.Parameter1 ~= sex then
                return nil
            end
        elseif fn ~= 72 or flags ~= 0 or condition.FormId ~= 'oblivion.esm:0x25200' then
            return nil
        end
    end
    return index
end

function Opening.Taunts(race, sex)
    local topic = Services.RecordService:GetRecord('oblivion.esm:0x32adf')
    local raceId = Appearance.RaceId(race)
    local result = {}

    for _, key in (topic and topic.InfoIds or {}) do
        local info = Services.RecordService:GetRecord(key)
        local index = info and TauntIndex(info.TES4Conditions or {}, raceId, if sex == 'Female' then 1 else 0)
        local id = string.match(key, '^oblivion%.esm:0x(%x+)$')

        if index and id then
            result[index] = tonumber(id, 16)
        end
    end
    return result
end

local function Responses(id)
    local record = Services.RecordService:GetRecord(string.format('oblivion.esm:0x%x', id))
    return if record and record.Responses then record.Responses else {}, record and record.ResponseNumbers
end

function Opening.new()
    local self = setmetatable({}, Opening)
    self.Request = Services.ReplicationService:GetEvent('Oblivion.Opening')
    self.Root = UI.Frame.new()
    self.Root.Name = 'PrisonOpening'
    self.Root.Size = LayoutVector.new(1, 0, 1, 0)
    self.Menu = Choices.new(self)
    self.Notice = QuestNotice.new(self)
    local changed = Services.ReplicationService:GetEvent('Oblivion.QuestChanged')
    self.QuestConnection = changed.OnClientEvent:Connect(function(...) self.Notice:Enqueue(...) end)
    self.Caption = UI.TextLabel.new()
    self.Caption.Font = 'Oblivion.Shadowed'
    self.Caption.TextColor = Theme.Highlight
    self.Caption.TextWrapped = true
    self.Caption.TextAlignH = Numidium.Enum.Alignment.Center
    self.Caption.TextAlignV = Numidium.Enum.Alignment.Center
    self.Caption.Size = LayoutVector.new(0.8, 0, 0.19, 0)
    self.Caption.Position = LayoutVector.new(0.1, 0, 0.68, 0)
    self.Caption.Parent = self.Root
    self.Speech = Speech.new()
    return self
end

function Opening:UpdateCreation(required)
    if required then
        if not self.Creation then
            self.Creation = CharacterCreation.new(self)
        end

        if not self.Creation.Capture then
            self.Creation:Open()
        end
    elseif self.Creation then
        self.Creation:Close()
    end
end

function Opening:Speak(ids)
    self.Speech:Stop(emperorId)
    self:Enqueue(ids)
end

function Opening:Enqueue(ids, voice)
    local player = Services.PlayerService.LocalPlayer.Actor
    for _, id in ids do
        local speaker = if voice then dreth elseif id == 0x32b12 then captain
            elseif id == 0x24de7 or id == 0x4f12b then glenroy else emperorId
        local target = if id == 0x32b12 then nil else player.Id

        self.Speech:Enqueue(speaker, target, id, voice or voices[id])
    end
end

function Opening:UpdateSpeech(actor, clock, stage, dt)
    local count = clock and clock:GetAttribute('ConvCount')
    if count ~= self.Count then
        self.Count = count
        self.Main = self.Main or Conversation()
        local cue = self.Main[count]

        if cue then
            local prefix = (folders[cue.Speaker] or 'imperial/m') .. '/charactergen_chargenmain'
            local target = if count == 11 then actor.Id else targets[count]

            self.Speech:Enqueue(cue.Speaker, target, cue.Id, prefix, function()
                self.Request:FireServer('LineFinished', tostring(count))
            end)
        end
    end

    local looking = {}
    if stage >= 12 and stage <= 17 then
        looking[emperorId] = actor.Id
    end
    if stage == 13 then
        looking[captain] = actor.Id
        looking[glenroy] = actor.Id
        local gate = Services.WorldService:GetObjectById(tostring(0x1fc44))

        if not self.Warned and gate and (gate.Position - actor.Position).Magnitude <= 200 then
            self.Warned = true
            self:Enqueue({0x4f12b})
        end
    end

    self.Speaking, self.Subtitles = self.Speech:Update(dt, looking)
    if self.AwaitingTaunts and not self.Speech.Channels[dreth] then
        self.AwaitingTaunts = nil
        self.Request:FireServer('TauntsFinished', '')
    end
end

function Opening:Converse(answer)
    local items = {}
    local function Topic(label, key)
        table.insert(items, {Text = label, Select = function()
            self.Request:FireServer('Answer', key)
            self.Pending = answer
        end})
    end
    if answer == 0x2ad1b then
        Topic('Farewell.', 'Finish')
    elseif answer == 0x2ad14 then
        Topic('I understand.', 'Goodbye')
    else
        if answer ~= 0x53261 then
            Topic("What's going on?", 'Events')
        end
        if answer ~= 0x2ad13 then
            Topic('Who are you?', 'Identity')
        end
        Topic('Why am I in prison?', 'Prison')
    end
    local line = if answer == 0 then 0x2ad84 else answer
    self.Talking = true
    self:Speak({line})
    self.Menu:Show('Uriel Septim', items, nil, nil, table.concat((Responses(line)), ' '))
end

function Opening:Activate()
    if self.Action == 'Talk' then
        self:Converse(self.Answer)
    else
        return false
    end
    return true
end

function Opening:ResizeModal()
    local width, height = UI.GetViewportSize()
    if self.Modal and self.Modal.Root.Visible then
        if self.Width ~= width or self.Height ~= height then
            self.Modal:Resize(width, height)
        end
    end
    self.Width, self.Height = width, height
end

function Opening:Update(dt)
    local actor = Services.PlayerService.LocalPlayer.Actor
    local clock = Services.WorldService:GetObjectById('simulation')
    local stage = clock and clock:GetAttribute('Charactergen') or 5
    local inside = actor.Parent and actor.Parent.Id == 'cell:ImperialDungeon01'
    local answer = actor:GetAttribute('Audience') or 0
    local creating = inside and not actor:GetAttribute('CharacterName')

    self:UpdateCreation(creating)
    self.Notice:Update()
    self:ResizeModal()
    if self.Notice.Pause then
        return
    end
    if self.Inside and not inside then
        self.Speech:Clear()
        self.Speaking = nil
        self.Count = nil
        self.Stage = nil
        self.AwaitingTaunts = nil
        self.Menu:Close()
        self.Pending = nil
        self.Talking = nil
    end
    self.Inside = inside
    self.Answer = answer
    self.Action = nil
    local prompt = ''

    if not creating and stage ~= self.Stage then
        self.Stage = stage
        if inside and (stage == 6 or stage == 9) then
            local taunts = Opening.Taunts(actor:GetAttribute('Race'), actor:GetAttribute('Sex'))
            local voice = 'high elf/m/charactergen_chargentaunt2'

            if stage == 6 then
                self.AwaitingTaunts = true
                for index = 1, 3 do
                    if taunts[index] then
                        self:Enqueue({taunts[index]}, voice)
                    end
                end
            else
                self.AwaitingTaunts = nil
                self:Enqueue({taunts[4]}, voice)
            end
        elseif inside and lines[stage] then
            self:Enqueue(lines[stage])
        end
        if stage ~= 17 then
            self.Pending = nil
            if self.Talking then
                self.Menu:Close()
                self.Talking = nil
            end
        end
    end
    if inside and not creating then
        self:UpdateSpeech(actor, clock, stage, dt)
        if stage == 13 then
            prompt = 'Stand back from the cell door.'
        elseif stage == 17 then
            local emperor = Services.WorldService:GetObjectById(tostring(0x32a18))
            if emperor and (actor.Position - emperor.Position).Magnitude <= 280 then
                self.Action = 'Talk'
                prompt = 'Activate to speak with Uriel Septim'
                if self.Pending and answer ~= self.Pending and answer ~= 1 and not Services.UIService:IsInputCaptured() then
                    self.Pending = nil
                    self:Converse(answer)
                end
            else
                prompt = 'Approach the Emperor.'
            end
        elseif stage >= 19 then
            local feet = actor.Position
            local reached = stage == 20 and math.abs(feet.X) < 240 and feet.Y > 1850 and feet.Z < -550
            if not reached then
                prompt = 'Follow the Blades through the passage.'
            elseif not self.Reached then
                self.Reached = true
                self.Arrival = 4
            end
            if self.Arrival and self.Arrival > 0 then
                self.Arrival -= dt
                prompt = 'You have reached the ambush chamber.'
            end
        end
    end
    local width, height = self.Width, self.Height
    self.Caption.Visible = inside and not Services.UIService:IsInputCaptured()
    self.Caption.TextSize = math.max(14, math.round(28 * math.min(width / 1280, height / 960)))
    self.Caption.Text = if self.Speaking then self.Subtitles else prompt
end

function Opening:Mount()
    self.Root.Parent = UI.Root
    self:Update(0)

    local function Input(key)
        if self.Modal and self.Modal.Root.Visible then
            self.Modal:OnInput(key)
        end
    end
    Services.UserInputService.KeyDown:Connect(function(event) Input(event.ScanCodeName) end)
    Services.UserInputService.GamepadButtonDown:Connect(function(event) Input(event.ButtonName) end)
    Services.RunService.PreRender:Connect(function(dt) self:Update(dt) end)
    Services.RunService.Stopping:Connect(function()
        self.Speech:Clear()
        if self.Creation then
            self.Creation:Close()
        end
        self.QuestConnection:Disconnect()
        self.Notice:Close()
        self.Root:Destroy()
    end)
end

return table.freeze(Opening)
