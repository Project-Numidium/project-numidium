local Services = Numidium.Services
local UI = Numidium.UI
local MorrowindUI = UI.Morrowind
local LayoutVector = UI.LayoutVector
local GridTrack = UI.GridTrack
local Layout = require('scripts.numidium-v2.ui.layout')
local StatBar = require('scripts.numidium-v2.morrowind.ui.components.stat_bar')
local Text = require('scripts.numidium-v2.morrowind.ui.conversation.text')
local Persuasion = require('scripts.numidium-v2.morrowind.ui.conversation.persuasion')
local Topics = require('scripts.numidium-v2.morrowind.ui.conversation.topics')
local fill = LayoutVector.new(1, 0, 1, 0)
local goodbye = Services.L10NService:GetGameString('sGoodbye', 'Goodbye')
local journal = Services.L10NService:GetGameString('sJournalEntry', 'Your journal has been updated.')

local addedItem = Services.L10NService:GetGameString('sNotifyMessage60', '%s has been added to your inventory.')
local addedItems = Services.L10NService:GetGameString('sNotifyMessage61', '%d %s has been added to your inventory.')
local removedItem = Services.L10NService:GetGameString('sNotifyMessage62', '%s has been removed from your inventory.')
local removedItems = Services.L10NService:GetGameString('sNotifyMessage63', '%d %s has been removed from your inventory.')

local Conversation = {}
Conversation.__index = Conversation

local function CreateScrollPanel(parent, padding)
    local frame = MorrowindUI.Box.new(parent, fill)
    local scroll = MorrowindUI.ScrollPanel.new()

    scroll.Root.Parent = Layout.Cell(frame, padding)
    scroll.Content.FitHeightToContent = true
    return scroll, frame
end

function Conversation.new(target, submit)
    local self = setmetatable({}, Conversation)
    self.Target = target
    self.Submit = submit
    self.History = {}

    local window = MorrowindUI.TitledWindow.new(target.Name, {MinimumWidth = 410, MinimumHeight = 200})
    local root = window.Root

    self.Root = root
    root.Name = 'DialogueWindow'
    root.Overlay = true
    root.ZIndex = 58
    root.Parent = UI.Root
    window.UseSavedBounds('Morrowind.Dialogue')

    local content = root:FindFirstDescendantByName('InnerContent')
    local body = Layout.Grid(content, {GridTrack.Fraction(1), GridTrack.Pixels(166)},
        {GridTrack.Fraction(1)}, UI.Insets.new(7, 7, 7, 7))

    body.GridColumnGap = 9
    self.Scroll = CreateScrollPanel(body, UI.Insets.new(7, 6, 4, 6))
    self.Scroll.Root.Name = 'Transcript'

    local sidebar = Layout.Grid(body, {GridTrack.Fraction(1)},
        {GridTrack.Pixels(18), GridTrack.Fraction(1), GridTrack.Pixels(24)})

    sidebar.GridColumn = 2
    sidebar.GridRowGap = 6

    self.Disposition = StatBar.new(Text.Disposition)
    self.Disposition.Root.Size = fill
    self.Disposition.Root.Parent = sidebar

    local topics, panel = CreateScrollPanel(sidebar, UI.Insets.new(6, 5, 4, 5))
    panel.GridRow = 2
    topics.Root.Name = 'Topics'
    self.Topics = Topics.new(topics, function(index) self:SelectTopic(index) end)

    self.Goodbye = MorrowindUI.Button.new()
    self.Goodbye.Label.Text = goodbye
    self.Goodbye.Root.Size = fill
    self.Goodbye.Root.GridRow = 3
    self.Goodbye.Root.Parent = sidebar
    self.Goodbye.Activated:Connect(function() self:SelectTopic(0) end)

    Services.RunService.PreRender:Connect(function() self:UpdateLayout() end, root)
    return self
end

function Conversation:SelectTopic(index)
    if not self.Persuasion and self.Page.CanClose and (index == 0 or not self.Page.Data.Finished) then
        self.Submit(index)
    end
end

function Conversation:Show(page)
    self.Root.Visible = true

    if not self.Capture then
        self.Capture = Services.UIService:CaptureInput(self.Root, {Pause = true})
    end

    if page.Data.Persuading then
        if not self.Persuasion then
            self.Persuasion = Persuasion.new(page, self.Submit)
        end

        return
    end

    local returning = self:ClosePersuasion()

    if self.Page and self.Page.Revision == page.Revision then
        return
    end

    self.Page = page
    self.Disposition:SetValue(page.Data.Disposition, 100)
    self.Goodbye.SetEnabled(page.CanClose)
    self.Topics:Refresh(page)

    self.FocusPersuasion = returning and page.CanClose and not page.Data.Finished

    if page.Text ~= '' or page.Data.JournalUpdated then
        table.insert(self.History, {
            Heading = if returning and page.Data.Heading ~= '' then Services.L10NService:GetGameString(
                's' .. string.gsub(page.Data.Heading, ' ', ''), page.Data.Heading) else page.Data.Heading,
            Response = page.Text,
            Notification = if page.Data.JournalUpdated then journal else nil,
            NotificationName = 'JournalUpdate',
        })
    end

    self.Dirty = true
    self.ScrollToEnd = not returning or page.Text ~= '' or page.Data.JournalUpdated
end

function Conversation:ClosePersuasion()
    if not self.Persuasion then
        return false
    end

    self.Persuasion:Destroy()
    self.Persuasion = nil
    return true
end

function Conversation:AppendNotification(name, text)
    table.insert(self.History, {NotificationName = name, Notification = text})
    self.Dirty = true
    self.ScrollToEnd = true
end

function Conversation:AppendJournal()
    self:AppendNotification('JournalUpdate', journal)
end

function Conversation:AppendInventoryChange(event)
    local action = event.Action
    local removed = action == 'Destroy' or action == 'Drop' or action == 'Transfer' or action == 'Use'

    if not event.Acquired and not removed then
        return
    end

    local singular = if event.Acquired then addedItem else removedItem
    local plural = if event.Acquired then addedItems else removedItems

    for _, item in ipairs(event.Items) do
        if item.Record and item.Count > 0 then
            local name = item.Record.Name
            local message = if item.Count == 1 then string.format(singular, name) else string.format(plural, item.Count, name)

            self:AppendNotification('InventoryUpdate', message)
        end
    end
end

function Conversation:Hide()
    self:ClosePersuasion()

    if self.Capture then
        self.Capture:Release()
        self.Capture = nil
    end

    self.Root.Visible = false
end

function Conversation:Destroy()
    self:Hide()
    self.Root:Destroy()
end

function Conversation:CreateChoices(parent)
    local page = self.Page

    if not page.Data.Answering and not page.Data.Finished then
        return
    end

    local choices = Layout.Column(parent)
    choices.Size = LayoutVector.new(1, 0, 0, 0)
    choices.FitHeightToContent = true

    for index, caption in ipairs(page.Options) do
        local text = if page.Data.Finished then goodbye else caption
        local button = Text.Button(choices, text, Text.Choice, function()
            if self.Page == page then
                self.Submit(index)
            end
        end)

        button.Root.Name = 'DialogueAnswer'
        button.Label.TextWrapped = true
        button.Label.FitHeightToContent = true
        button.Root.FitHeightToContent = true
        self.Scroll.RevealOnFocus(button.Root)
    end
end

function Conversation:RenderHistory(width)
    if self.Rows then
        self.Rows:Destroy()
    end

    self.Rows = Layout.Column(self.Scroll.Content, 8)
    self.Rows.Size = LayoutVector.new(1, 0, 0, 0)
    self.Rows.FitHeightToContent = true

    local function SelectTopic(index)
        self:SelectTopic(index)
    end

    for _, entry in ipairs(self.History) do
        if entry.Response then
            local block = Layout.Column(self.Rows)
            block.Size = LayoutVector.new(1, 0, 0, 0)
            block.FitHeightToContent = true

            if entry.Heading and entry.Heading ~= '' then
                Text.Paragraph(block, entry.Heading, Text.Heading)
            end

            Text.Response(block, entry.Response, width, self.Topics.Links, SelectTopic)
        end

        if entry.Notification then
            Text.Paragraph(self.Rows, entry.Notification, Text.Notification).Name = entry.NotificationName
        end
    end

    self:CreateChoices(self.Rows)
end

function Conversation:UpdateLayout()
    if not self.Root.Visible or not self.Page then
        return
    end

    local width = self.Scroll.Content.AbsoluteSize.X

    if width <= 0 then
        return
    end

    if self.Dirty or width ~= self.Width then
        self.Dirty = false
        self.Width = width
        self:RenderHistory(width)
        return
    end

    -- The nested capture releases after the rebuilt topic widgets have been laid out.
    if self.FocusPersuasion and self.Topics.Persuasion then
        self.FocusPersuasion = false
        self.Topics.Persuasion:Focus()
    end

    if self.ScrollToEnd then
        self.Scroll.SetPosition(0, self.Rows.AbsoluteSize.Y)
        self.ScrollToEnd = false
    end
end

return table.freeze(Conversation)
