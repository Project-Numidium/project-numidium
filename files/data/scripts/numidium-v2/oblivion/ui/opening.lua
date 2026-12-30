local Services = Numidium.Services
local UI = Numidium.UI
local LayoutVector = UI.LayoutVector
local Sound = Services.SoundService
local Choices = require('scripts.numidium-v2.oblivion.ui.components.choices')
local Theme = require('scripts.numidium-v2.oblivion.ui.theme')
local Appearance = require('scripts.numidium-v2.oblivion.appearance')
local Opening = {}
Opening.__index = Opening

local races = Appearance.Races
local voices = {
    [0x3333f] = 'high elf/m/charactergen_chargentaunt2',
    [0x4f235] = 'high elf/m/charactergen_chargentaunt2',
    [0x32b0b] = 'imperial/f/charactergen_chargenmain',
    [0x32b0c] = 'imperial/m/charactergen_chargenmain',
    [0x32b0d] = 'imperial/f/charactergen_chargenmain',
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
    [6] = {0x3333f},
    [9] = {0x4f235},
    [12] = {0x32b0b, 0x32b0c, 0x32b0d},
    [13] = {0x4f12b},
    [15] = {0x24de7},
    [16] = {0x32b11},
    [19] = {0x32b12},
}

local function Responses(id)
    local record = Services.RecordService:GetRecord(string.format('oblivion.esm:0x%x', id))
    return if record and record.Responses then record.Responses else {}
end

function Opening.new()
    local self = setmetatable({}, Opening)
    self.Request = Services.ReplicationService:GetEvent('Oblivion.Opening')
    self.Root = UI.Frame.new()
    self.Root.Name = 'PrisonOpening'
    self.Root.Size = LayoutVector.new(1, 0, 1, 0)
    self.Menu = Choices.new(self)
    self.Caption = UI.TextLabel.new()
    self.Caption.Font = 'Oblivion.Shadowed'
    self.Caption.TextColor = Theme.Highlight
    self.Caption.TextWrapped = true
    self.Caption.TextAlignH = Numidium.Enum.Alignment.Center
    self.Caption.TextAlignV = Numidium.Enum.Alignment.Center
    self.Caption.Size = LayoutVector.new(0.8, 0, 0.19, 0)
    self.Caption.Position = LayoutVector.new(0.1, 0, 0.77, 0)
    self.Caption.Parent = self.Root
    return self
end

function Opening:Customize(name, sex, race, values, options, face)
    local preview = assert(Appearance.Validate(Appearance.Encode(values), options))
    local width, height = UI.GetViewportSize()
    local items = {}

    preview.Race = race
    preview.Sex = sex
    Services.CameraService:SetActorPreview(preview, -11 * width / height, 36, -119, math.pi + math.atan(11 * width / height / 36))
    self.Menu.Side = true

    local function Refresh(showFace)
        self:Customize(name, sex, race, values, options, showFace)
    end

    local function Clear()
        self.Menu.Side = false
        Services.CameraService:SetActorPreview(nil)
    end

    local function Cycle(key, label, minimum, maximum, step, caption)
        local value = values[key]

        table.insert(items, {Text = label .. '  ' .. (caption or tostring(value)), Select = function()
            values[key] = if value + step > maximum then minimum else value + step
            Refresh(face)
        end})
    end

    if face then
        Cycle('Age', 'Age', 18, 80, 2)
        Cycle('Shade', 'Complexion', -5, 5, 1)
        Cycle('Flush', 'Skin tone', -5, 5, 1)
        Cycle('Chin', 'Chin width', -5, 5, 1)
        Cycle('Nose', 'Nose length', -5, 5, 1)
        Cycle('EyesHeight', 'Eye height', -5, 5, 1)
        self.Menu:Show('Face', items, function() Refresh(false) end, nil, nil, 'Done')
        return
    end

    table.insert(items, {Text = 'Finish', Select = function()
        Clear()
        self.Menu:Prompt(name .. '  /  ' .. sex .. '  /  ' .. race, 'Begin', function()
            self.Request:FireServer('Create', name, race, sex, Appearance.Encode(values))
        end, nil, function() Refresh(false) end)
    end})
    table.insert(items, {Text = 'Face and Age', Select = function() Refresh(true) end})

    for _, key in {'Hair', 'Eyes'} do
        local record = options[key][values[key]]
        if record then
            Cycle(key, key, 1, #options[key], 1, if record.Name ~= '' then record.Name else record.EditorId)
        end
    end
    Cycle('Color', 'Hair color', 1, #Appearance.Colors, 1, Appearance.Colors[values.Color][1])
    Cycle('Length', 'Hair length', 0, 10, 1)
    self.Menu:Show('Appearance', items, function()
        Clear()
        self:ChooseRace(name, sex)
    end)
end

function Opening:ChooseRace(name, sex)
    local items = {}
    for _, race in races do
        table.insert(items, {Text = race, Select = function()
            local options = Appearance.Options(race, sex, Services.RecordService)
            self:Customize(name, sex, race, table.clone(Appearance.Default), options, false)
        end})
    end
    self.Menu:Show('Race', items, function() self:ChooseSex(name) end)
end

function Opening:ChooseSex(name)
    local items = {}
    for _, sex in {'Male', 'Female'} do
        table.insert(items, {Text = sex, Select = function() self:ChooseRace(name, sex) end})
    end
    self.Menu:Show('Sex', items, function() self:Create(name) end)
end

function Opening:Create(name)
    self.Menu:Prompt('Enter your name', 'Continue', function(value)
        self:ChooseSex(string.match(value, '^%s*(.-)%s*$'))
    end, {
        Default = name,
        Validate = function(value)
            return #value <= 64 and string.find(value, '%S') ~= nil and not string.find(value, '%c')
        end,
    })
end

function Opening:Speak(ids)
    self.Queue = {}
    if self.Speaking then
        Sound.StopVoice()
        self.Speaking = nil
    end
    for _, id in ids do
        for index, text in Responses(id) do
            table.insert(self.Queue, {
                Text = text,
                Path = string.format('voice/oblivion.esm/%s_%08x_%d.mp3', voices[id], id, index),
            })
        end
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
    self.Menu:Show('Uriel Septim', items, nil, nil, table.concat(Responses(line), ' '))
end

function Opening:Activate()
    if self.Action == 'Create' then
        self:Create()
    elseif self.Action == 'Talk' then
        self:Converse(self.Answer)
    else
        return false
    end
    return true
end

function Opening:Update(dt)
    local actor = Services.PlayerService.LocalPlayer.Actor
    local clock = Services.WorldService:GetObjectById('simulation')
    local stage = clock and clock:GetAttribute('Charactergen') or 5
    local inside = actor.Parent and actor.Parent.Id == 'cell:ImperialDungeon01'
    local answer = actor:GetAttribute('Audience') or 0
    if self.Inside and not inside then
        self:Speak({})
        self.Menu:Close()
        self.Pending = nil
        self.Talking = nil
    end
    self.Inside = inside
    self.Answer = answer
    self.Action = nil
    local prompt = ''

    if stage ~= self.Stage then
        self.Stage = stage
        if inside then
            self:Speak(lines[stage] or {})
        end
        if stage ~= 17 then
            self.Pending = nil
            if self.Talking then
                self.Menu:Close()
                self.Talking = nil
            end
        end
    end
    if self.Speaking then
        self.Remaining -= dt
        if self.Remaining <= 0 and Sound.IsVoiceDone() then
            self.Speaking = nil
        end
    end
    if not self.Speaking and self.Queue and #self.Queue > 0 then
        self.Speaking = table.remove(self.Queue, 1)
        self.Remaining = math.max(1.5, #self.Speaking.Text / 22)
        Sound.PlayVoice(self.Speaking.Path)
    end
    if inside then
        if not actor:GetAttribute('CharacterName') then
            self.Action = 'Create'
            prompt = 'Activate to create your character'
        elseif stage == 13 then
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
    local width, height = UI.GetViewportSize()
    if self.Modal and self.Modal.Root.Visible then
        if self.Width ~= width or self.Height ~= height then
            self.Modal:Resize(width, height)
        end
    end
    self.Width, self.Height = width, height
    self.Caption.Visible = inside and not Services.UIService:IsInputCaptured()
    self.Caption.TextSize = math.max(14, math.round(28 * math.min(width / 1280, height / 960)))
    self.Caption.Text = if self.Speaking then self.Speaking.Text else prompt
end

function Opening:Mount()
    self.Root.Parent = UI.Root
    local function Input(key)
        if self.Modal and self.Modal.Root.Visible then
            self.Modal:OnInput(key)
        end
    end
    Services.UserInputService.KeyDown:Connect(function(event) Input(event.ScanCodeName) end)
    Services.UserInputService.GamepadButtonDown:Connect(function(event) Input(event.ButtonName) end)
    Services.RunService.PreRender:Connect(function(dt) self:Update(dt) end)
    Services.RunService.Stopping:Connect(function()
        if self.Speaking then
            Sound.StopVoice()
        end
        self.Root:Destroy()
    end)
end

return table.freeze(Opening)
