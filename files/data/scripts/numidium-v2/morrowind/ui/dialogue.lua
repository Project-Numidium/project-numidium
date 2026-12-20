local Services = Numidium.Services
local InteractionService = Services.InteractionService
local InteractionViewService = Services.InteractionViewService
local UI = Numidium.UI
local MorrowindUI = UI.Morrowind
local LayoutVector = UI.LayoutVector
local Layout = require('scripts.numidium-v2.ui.layout')
local Controls = require('scripts.numidium-v2.morrowind.ui.inventory.controls')
local Conversation = require('scripts.numidium-v2.morrowind.ui.conversation.window')
local MessageStack = require('scripts.numidium-v2.morrowind.ui.message_stack')
local Reader = require('scripts.numidium-v2.morrowind.ui.reader.reader')
local ClassDialog = require('scripts.numidium-v2.morrowind.ui.class.dialog')
local BirthSignDialog = require('scripts.numidium-v2.morrowind.ui.birthsign_dialog')
local ReviewDialog = require('scripts.numidium-v2.morrowind.ui.review_dialog')
local RaceDialog = require('scripts.numidium-v2.morrowind.ui.race_dialog')
local MessagePrompt = require('scripts.numidium-v2.morrowind.ui.message_prompt')
local Translate = Services.L10NService.GetContext('Interface')

local Dialogue = {}
Dialogue.__index = Dialogue

function Dialogue.new()
    local self = setmetatable({}, Dialogue)
    self.Player = Services.PlayerService.LocalPlayer
    self.Modal = MorrowindUI.MessageModal.new(UI.Root, {Width = 590, Height = 360, ZIndex = 58})

    local body = Layout.Column(self.Modal.Content, 6, UI.Insets.new(10, 6, 10, 6))

    self.Messages = MessageStack.Get()

    self.Caption = Controls.CreateLabel(body, '')
    self.Scroll = MorrowindUI.ScrollPanel.new()
    self.Scroll.Root.Size = LayoutVector.new(1, 0, 0, 0)
    self.Scroll.Root.FlexGrow = 1
    self.Scroll.Content.FitHeightToContent = true
    self.Scroll.Root.Parent = body

    self.Close = Controls.CreateButton(body, Translate('Close'))
    self.Close.Root.FlexAlignSelf = Numidium.Enum.Alignment.End

    return self
end

function Dialogue:RefreshSpeech()
    local line = InteractionService:GetSpeech()

    if line and self.LastVoice == line.Revision then
        return
    end

    self.Voice = nil
    self.Speaker = nil

    if not line then
        return
    end

    self.LastVoice = line.Revision
    self.Voice = line.Revision
    self.Speaker = line.Speaker

    if Services.SettingsService.Interface.Subtitles then
        self.Messages:Show(line.Text)
    end

    Services.SoundService.PlayVoice(line.File, line.Speaker)
end

function Dialogue:Mount()
    InteractionViewService:Enable()

    self.Player:GetPropertyChangedSignal('Speech'):Connect(function() self:RefreshSpeech() end)
    self:RefreshSpeech()

    Services.RunService.PreRender:Connect(function()
        if self.Voice and Services.SoundService.IsVoiceDone(self.Speaker) then
            InteractionService:FinishSpeech(self.Voice)
            self.Voice = nil
            self.Speaker = nil
        end

        if self.LocalRevision ~= InteractionViewService:GetRevision() then
            self:Refresh()
        end
    end)

    Services.InventoryService.TransactionCommitted:Connect(function(event)
        self:OnInventoryTransaction(event)
    end)

    self.Player:GetPropertyChangedSignal('Interaction'):Connect(function() self:Refresh() end)
    self.Close.Activated:Connect(function() self:Choose(0) end)

    Services.UserInputService.KeyDown:Connect(function(event)
        if event.ScanCodeName == 'Escape' then
            self:Choose(0)
        end
    end)

    Services.UserInputService.GamepadButtonDown:Connect(function(event)
        if event.ButtonName == 'b' then
            self:Choose(0)
        end
    end)

    self:Refresh()
end

function Dialogue:OnInventoryTransaction(event)
    local actor = self.Player.Actor

    if not actor or event.ActorId ~= actor.Id then
        return
    end

    -- Transactions can arrive before the Interaction change signal for the same response.
    local page = InteractionService:GetCurrent()

    if not page or not page.Data.Dialogue or InteractionViewService:GetPage() then
        return
    end

    if not self.Conversation or self.Conversation.Target ~= page.Target or self.Page.Revision ~= page.Revision then
        self:Render(page)
    end

    self.Conversation:AppendInventoryChange(event)
end

function Dialogue:Choose(index, text)
    local page = self.Page

    if not page or (index == 0 and (page.Prompt or page.CanClose == false)) then
        return
    end

    if page.Target or page.Prompt then
        return InteractionService:Choose(page.Revision, index, text)
    else
        InteractionViewService:Choose(page.Revision, index, self.Hours)
    end
end

function Dialogue:Refresh()
    self.LocalRevision = InteractionViewService:GetRevision()
    self:Render(InteractionViewService:GetPage() or InteractionService:GetCurrent())
end

function Dialogue:CreateHourSelector()
    local label = Controls.CreateLabel(self.Rows, Translate('DurationHour', {hours = 1}))
    local slider = MorrowindUI.Slider.new()
    slider.Maximum = 24
    slider.Minimum = 1
    slider.Step = 1
    slider.Value = 1
    slider.Root.Size = LayoutVector.new(1, 0, 0, 18)
    slider.Root.Parent = self.Rows

    slider.ValueChanged:Connect(function(value)
        self.Hours = value
        label.Text = Translate('DurationHour', {hours = value})
    end)

    return slider.Root
end

function Dialogue:ShowPrompt(page)
    self.Modal.Close()

    local function Submit(index, text)
        return self:Choose(index, text)
    end

    if page.Prompt == 'Review' then
        self.Prompt = ReviewDialog.new(Submit, page.Options)
    elseif page.Prompt == 'Name' then
        self.Prompt = MessagePrompt.ShowName(Submit, self.Player.Actor:GetAttribute('Name'))
    elseif page.Prompt == 'Race' then
        self.Prompt = RaceDialog.new(Submit)
    elseif page.Prompt == 'BirthSign' then
        self.Prompt = BirthSignDialog.new(Submit)
    elseif page.Prompt == 'Class' then
        self.Prompt = ClassDialog.new(Submit, page.Speaker)
    elseif page.Prompt == 'Message' then
        self.Prompt = MessagePrompt.ShowChoices(MessageStack.FormatMessage(page.Text), page.Options, Submit)
    end
end

function Dialogue:Render(page)
    if self.Prompt then
        self.Prompt:Destroy()
        self.Prompt = nil
    end

    self.Page = page
    self.Hours = 1

    local data = page and page.Data
    self.Messages.Conversation = nil

    if self.Conversation and (not page or page.Target ~= self.Conversation.Target) then
        self.Conversation:Destroy()
        self.Conversation = nil
    end

    if data and data.Dialogue then
        self.Modal.Close()

        if not self.Conversation then
            self.Conversation = Conversation.new(page.Target, function(index) self:Choose(index) end)
        end

        self.Messages.Conversation = self.Conversation
        self.Conversation:Show(page)
        return
    end

    if self.Conversation then
        self.Conversation:Hide()
    end

    if not page then
        self.Modal.Close()
        return
    end

    if page.Target and page.Target:IsA('Book') then
        self.Modal.Close()
        self.Prompt = Reader.new(page, function(index) return self:Choose(index) end)
        return
    end

    if page.Prompt == 'Name' or page.Prompt == 'Message'
        or page.Prompt == 'Race' or page.Prompt == 'Class' or page.Prompt == 'BirthSign' or page.Prompt == 'Review' then
        self:ShowPrompt(page)
        return
    end

    if self.Rows then
        self.Rows:Destroy()
    end

    self.Close.Root.Visible = not page.Prompt and page.CanClose ~= false
    self.Caption.Text = page.Title or page.Prompt or page.Target.Name

    if page.Disposition then
        self.Caption.Text ..= string.format('  (%d/100)', page.Disposition)
    end

    self.Rows = Layout.Column(self.Scroll.Content, 4)
    self.Rows.FlexAlignItems = Numidium.Enum.Alignment.Start

    local message = Controls.CreateLabel(self.Rows, page.Text)
    message.MaxWidth = 530
    message.MinHeight = 22
    message.TextWrapped = true
    message.FitHeightToContent = true
    message.TextAlignH = Numidium.Enum.Alignment.Start

    local firstButton

    if page.Hours then
        firstButton = self:CreateHourSelector()
    end

    for index, caption in ipairs(page.Options) do
        local button = Controls.CreateButton(self.Rows, caption)
        firstButton = firstButton or button.Root

        button.Activated:Connect(function() self:Choose(index) end)
    end

    self.Scroll.SetPosition(0, 0)
    local focus = firstButton or self.Close.Root

    self.Modal.Open(focus)
    focus:Focus()
end

return table.freeze(Dialogue)
