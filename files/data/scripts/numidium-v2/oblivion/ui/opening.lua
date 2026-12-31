local Services = Numidium.Services
local UI = Numidium.UI
local LayoutVector = UI.LayoutVector
local Speech = require('scripts.numidium-v2.oblivion.speech')
local Choices = require('scripts.numidium-v2.oblivion.ui.components.choices')
local Theme = require('scripts.numidium-v2.oblivion.ui.theme')
local CharacterCreation = require('scripts.numidium-v2.oblivion.ui.character_creation')
local QuestNotice = require('scripts.numidium-v2.oblivion.ui.quest_notice')
local Opening = {}
Opening.__index = Opening

local emperorId = 0x32a18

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

function Opening:Converse(answer)
    local items = {}
    local function Topic(label, key)
        table.insert(items, {Text = label, Select = function()
            self.Request:FireServer('Answer', key)
            self.Pending = answer
        end})
    end
    local actor = Services.PlayerService.LocalPlayer.Actor
    local emperor = Services.WorldService:GetObjectById(tostring(emperorId))
    local key = actor:GetAttribute('AudienceInfo')
    local info = key and Services.RecordService:GetRecord(key)
    if not emperor or not info then
        return
    end
    for id in string.gmatch(actor:GetAttribute('AudienceChoices') or '', '[^|]+') do
        local topic = Services.RecordService:GetRecord(id)
        if topic then
            Topic(topic.Name, id)
        end
    end
    if not info.ChoiceTopicIds then
        Topic('Farewell.', 'Finish')
    end
    self.Talking = true
    self.Speech:Stop(emperorId)
    self.Speech:Say(emperor, actor.Id, info.TopicId, key)
    self.Menu:Show(emperor.Name, items, nil, nil, table.concat(info.Responses, ' '))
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
        self.SpeechCell, self.Actors = nil, nil
        self.Speaking = nil
        self.Stage = nil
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
        if stage ~= 17 then
            self.Pending = nil
            if self.Talking then
                self.Menu:Close()
                self.Talking = nil
            end
        end
    end
    if inside and not creating then
        self:UpdateSpeech(actor, dt)
        if stage == 13 then
            prompt = 'Stand back from the cell door.'
        elseif stage == 17 then
            local emperor = Services.WorldService:GetObjectById(tostring(0x32a18))
            if emperor and actor:GetAttribute('AudienceInfo') and (actor.Position - emperor.Position).Magnitude <= 280 then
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
        self.SpeechConnection:Disconnect()
        self.ActorConnection:Disconnect()
        self.Notice:Close()
        self.Root:Destroy()
    end)
end

return table.freeze(Opening)
