local Services = Numidium.Services
local UI = Numidium.UI
local LayoutVector = UI.LayoutVector
local Speech = require('scripts.numidium-v2.oblivion.speech')
local Theme = require('scripts.numidium-v2.oblivion.ui.theme')
local Dialogue = require('scripts.numidium-v2.oblivion.ui.dialogue')
local CharacterCreation = require('scripts.numidium-v2.oblivion.ui.character_creation')
local QuestNotice = require('scripts.numidium-v2.oblivion.ui.quest_notice')
local Opening = {}
Opening.__index = Opening

function Opening.new()
    local self = setmetatable({}, Opening)
    self.Request = Services.ReplicationService:GetEvent('Oblivion.Opening')
    self.Root = UI.Frame.new()
    self.Root.Name = 'PrisonOpening'
    self.Root.Size = LayoutVector.new(1, 0, 1, 0)
    self.Menu = Dialogue.new(self)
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
    self.ActorConnection = Services.WorldService.ObjectAdded:Connect(function(other)
        if self.Actors and other:IsA('Actor') and tonumber(other.Id) then
            self.Actors[tonumber(other.Id)] = other
        end
    end)
    local speech = Services.ReplicationService:GetEvent('Oblivion.Speech')
    self.SpeechConnection = speech.OnClientEvent:Connect(function(form, target, topic, info, serial)
        local player = Services.PlayerService.LocalPlayer.Actor
        local speaker = Services.WorldService:GetObjectById(tostring(form))
        if speaker and player and speaker.Parent == player.Parent then
            local listener = if target == 0x14 then player.Id elseif target ~= 0 then target else nil
            self.Speech:Say(speaker, listener, topic, info, function()
                self.Request:FireServer('LineFinished', tostring(serial))
            end)
        end
    end)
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

function Opening:UpdateSpeech(actor, dt)
    if self.SpeechCell ~= actor.Parent then
        self.SpeechCell = actor.Parent
        self.Actors = {}
        for _, other in self.SpeechCell:GetChildren() do
            if other:IsA('Actor') and tonumber(other.Id) then
                self.Actors[tonumber(other.Id)] = other
            end
        end
    end
    local looking = {}
    for id, other in self.Actors do
        if not other.IsValid then
            self.Actors[id] = nil
        elseif other.Parent == self.SpeechCell then
            local target = other:GetAttribute('LookTarget')
            looking[id] = if target == 0x14 then actor.Id else target
        end
    end
    self.Speaking, self.Subtitles = self.Speech:Update(dt, looking)
end

function Opening:EndConversation()
    if self.Talking then
        self.Speech:Stop(self.Talking)
        self.Menu:Close()
        self.Talking = nil
    end
end

function Opening:UpdateConversation(actor)
    local id = actor:GetAttribute('DialogueSpeaker')
    local speaker = id and Services.WorldService:GetObjectById(tostring(id))
    if not speaker or speaker.Parent ~= actor.Parent or self.Talking ~= id then
        self:EndConversation()
        if not speaker or speaker.Parent ~= actor.Parent then
            return
        end
    end

    local revision = actor:GetAttribute('DialogueRevision')
    if self.Talking and self.Revision == revision then
        self.Menu:UpdateLine()
        return
    end

    local key = actor:GetAttribute('DialogueInfo')
    local info = key and Services.RecordService:GetRecord(key)
    if not info then
        return
    end

    local function Answer(choice)
        self.Request:FireServer('Answer', choice, revision)
    end

    local items, heard = {}, {}
    for topicId in string.gmatch(actor:GetAttribute('DialogueHeard') or '', '[^|]+') do
        heard[topicId] = true
    end
    for topicId in string.gmatch(actor:GetAttribute('DialogueChoices') or '', '[^|]+') do
        local topic = Services.RecordService:GetRecord(topicId)
        if topic then
            table.insert(items, {Text = topic.Name, Heard = heard[topicId], Select = function() Answer(topicId) end})
        end
    end

    local function Finish()
        Answer('Finish')
    end

    self.Revision = revision
    self.Talking = id
    self.Speech:Stop(id)
    self.Speech:Say(speaker, actor.Id, info.TopicId, key)
    local goodbye = if #items == 0 then Finish else nil
    self.Menu:Show(speaker, items, goodbye)
    self.Menu.AutoClose = goodbye and bit32.band(info.ResponseFlags or 0, 1) ~= 0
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
    if self.SpeechCell and self.SpeechCell ~= actor.Parent then
        self.Speech:Clear()
        self.SpeechCell, self.Actors = nil, nil
        self.Speaking = nil
        self:EndConversation()
    end
    self.Answer = answer
    local prompt = ''
    if actor.Parent and not creating then
        self:UpdateSpeech(actor, dt)
        self:UpdateConversation(actor)
    else
        self:EndConversation()
    end
    if inside and not creating then
        if stage == 13 then
            prompt = 'Stand back from the cell door.'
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
        self:EndConversation()
        self.Speech:Clear()
        if self.Creation then
            self.Creation:Close()
        end
        self.QuestConnection:Disconnect()
        self.SpeechConnection:Disconnect()
        self.ActorConnection:Disconnect()
        self.Notice:Close()
        self.Root:Destroy()
    end)
end

return table.freeze(Opening)
