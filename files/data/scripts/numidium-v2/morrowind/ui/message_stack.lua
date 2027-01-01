local Services = Numidium.Services
local UI = Numidium.UI
local LayoutVector = UI.LayoutVector
local Enum = Numidium.Enum
local Layout = require('scripts.numidium-v2.ui.layout')
local TimeProgress = require('scripts.numidium-v2.morrowind.ui.components.time_progress')

local maxMessages = 3
local messageWidth = 320
local messageTime = Numidium.Morrowind.Records.GameSettings:Get('fMessageTimePerChar')
local secondsPerCharacter = if messageTime and type(messageTime.Value) == 'number' then messageTime.Value else 0.1
local journalEntry = Services.L10NService:GetGameString('sJournalEntry', 'Your journal has been updated.')
local crimeReported = Services.L10NService:GetGameString('sCrimeMessage', 'Your crime has been reported!')
local overencumbered = Services.L10NService:GetGameString('sNotifyMessage59', '')
local sharedStack

local MessageStack = {}
MessageStack.__index = MessageStack

local actions = {
    sForward = 'MoveForward', sBack = 'MoveBackward', sLeft = 'MoveLeft', sRight = 'MoveRight',
    sActivate = 'Activate', sRestKey = 'Rest', sInventory = 'Inventory', sJournal = 'Journal',
    sJump = 'Jump', sRun = 'Run', sReady_Weapon = 'ToggleWeapon',
}

local function CurrentBinding(key)
    local action = actions[key]
    local binding = action and Services.InputActionService:GetBinding(action, 'KeyboardMouse')

    return if binding then binding.DisplayName else key:sub(2)
end

local function GameString(key)
    return Services.L10NService:GetGameString(key, '#{' .. key .. '}')
end

function MessageStack.FormatMessage(text)
    local bound = text:gsub('%^#{([%w_]+)}', CurrentBinding)

    return (bound:gsub('#{(s%w+)}', GameString))
end

function MessageStack.new(limit)
    local self = setmetatable({}, MessageStack)
    self.Limit = limit or maxMessages
    self.Messages = {}
    self.Rows = {}

    -- The overlay is a Frame so the stack never participates in the HUD layout.
    self.Root = UI.Frame.new()
    self.Root.Name = 'MessageStack'
    self.Root.Size = LayoutVector.new(1, 0, 1, 0)
    self.Root.Overlay = true
    self.Root.ZIndex = 57
    self.Root.Parent = UI.Root

    self.Column = Layout.Column(self.Root, 4, UI.Insets.new(0, 0, 0, 48))
    self.Column.FlexAlignItems = Enum.Alignment.Center
    self.Column.FlexJustifyContent = Enum.Justification.End

    return self
end

-- Each world CLIENT shares one stack across dialogue and gameplay UI.
function MessageStack.Get()
    if not sharedStack then
        sharedStack = MessageStack.new()
        sharedStack:Mount()
    end

    return sharedStack
end

function MessageStack:Mount()
    local notifications = Services.ReplicationService:GetEvent('Numidium.Notification')
    local increased = Services.ReplicationService:GetEvent('Numidium.SkillIncreased')

    self:UpdateBounty()

    increased.OnClientEvent:Connect(function(...) self:OnSkillIncreased(...) end)

    notifications.OnClientEvent:Connect(function(...)
        self:Show(MessageStack.FormatMessage(table.concat({...})))
    end)

    Services.UIService.Notification:Connect(function(text)
        self:Show(text)
    end)

    Services.RunService.PreRender:Connect(function(dt)
        self:Update(dt)
    end)
end

function MessageStack:OnSkillIncreased(id, level, canLevelUp, advanced)
    if not self.SkillNames then
        self.SkillNames = {}

        for _, skill in Numidium.MorrowindServices.CharacterService:GetSkills() do
            self.SkillNames[skill.Id] = skill.Name
        end
    end

    local format = Services.L10NService:GetGameString('sNotifyMessage39', 'Your %s skill has increased to %d.')

    if advanced then
        TimeProgress.new(2)
    end

    Services.SoundService.playSound('skillraise')
    self.Root:BringToFront()
    self:Show(string.format(format, self.SkillNames[id] or id, level))

    if canLevelUp then
        self:Show(Services.L10NService:GetGameString('sLevelUpMsg', ''))
    end
end

function MessageStack:CreateRow()
    local box = UI.Morrowind.MessageBox.new()
    box.Root.Size = LayoutVector.new(1, 0, 0, 0)
    box.Root.MaxWidth = messageWidth
    box.Root.FitHeightToContent = true
    box.Content.Padding = UI.Insets.new(8, 8, 8, 8)

    local label = UI.Morrowind.Label.new()
    label.TextWrapped = true
    label.FitHeightToContent = true
    label.TextColor = UI.Morrowind.Constants.TextColor
    label.TextAlignH = Enum.Alignment.Center
    label.TextAlignV = Enum.Alignment.Center
    label.Size = LayoutVector.new(1, 0, 1, 0)
    label.Parent = box.Content

    box.Root.Parent = self.Column

    return {Box = box, Label = label}
end

function MessageStack:RefreshRows()
    -- Flex lays out rows from top to bottom. The oldest notice sits nearest the bottom.
    for index, message in ipairs(self.Messages) do
        local row = self.Rows[index] or self:CreateRow()

        row.Label.Text = message.Text
        self.Rows[index] = row
    end

    while #self.Rows > #self.Messages do
        local row = table.remove(self.Rows)

        row.Box.Root:Destroy()
    end
end

function MessageStack:ShowSubtitle(text)
    if text == '' then
        return
    end

    local conversation = self.Dialogue and self.Dialogue:GetConversation()

    if conversation then
        conversation:AppendNotification('DialogueSubtitle', text)
    else
        self:Show(text)
    end
end

function MessageStack:Show(text)
    -- Journal updates from scripts outside the current response also belong in the transcript.
    if text == journalEntry and self.Dialogue then
        local conversation = self.Dialogue:GetConversation()

        if conversation then
            conversation:AppendJournal()
            return
        end
    end

    if text == '' or self.Limit <= 0 then
        return
    end

    local duration = (utf8.len(text) or #text) * secondsPerCharacter

    -- The engine repeats this warning every frame while trying to move.
    if text == overencumbered then
        for _, message in ipairs(self.Messages) do
            if message.Text == text then
                message.Remaining = duration
                return
            end
        end
    end

    table.insert(self.Messages, 1, {Text = text, Remaining = duration})

    if #self.Messages > self.Limit then
        table.remove(self.Messages)
    end

    self:RefreshRows()
end

-- Sample the local character once per frame so Take All produces one report.
-- An existing bounty on load or a replacement character is the starting value.
function MessageStack:UpdateBounty()
    local player = Services.PlayerService.LocalPlayer
    local actor = player and player.Actor
    local bounty = actor and actor:GetAttribute('Bounty')

    if actor == self.Actor and self.Bounty and bounty and bounty > self.Bounty then
        self:Show(crimeReported)
    end

    self.Actor = actor
    self.Bounty = bounty
end

function MessageStack:Update(dt)
    self:UpdateBounty()

    local count = #self.Messages

    for index = count, 1, -1 do
        local message = self.Messages[index]

        message.Remaining -= dt

        if message.Remaining <= 0 then
            table.remove(self.Messages, index)
        end
    end

    if #self.Messages ~= count then
        self:RefreshRows()
    end
end

return table.freeze(MessageStack)
