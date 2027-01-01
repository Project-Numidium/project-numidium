local UI = Numidium.UI
local Services = Numidium.Services
local LayoutVector = UI.LayoutVector
local Reader = require('scripts.numidium-v2.morrowind.ui.reader.reader')
local Document = require('scripts.numidium-v2.morrowind.ui.reader.document')
local Keywords = require('scripts.numidium-v2.morrowind.keywords')
local PrivatePages = require('scripts.numidium-v2.private_pages')
local Image = require('scripts.numidium-v2.morrowind.ui.components.image')
local TextButton = require('scripts.numidium-v2.ui.components.text_button')
local FontColor = require('scripts.numidium-v2.morrowind.ui.components.font_color')
local topicInk = FontColor('journal_topic', '#000000')
local topicHover = FontColor('journal_topic_over', '#990000')
local topicPressed = FontColor('journal_topic_pressed', '#730000')
local Engine = Services.L10NService.GetContext('NumidiumEngine')
local Calendar = Services.L10NService.GetContext('Calendar')
local red = Numidium.Colors:FromRGB(153, 0, 0)
local black = Numidium.Colors:FromRGB(0, 0, 0)
local format = {Width = 705, Height = 390, Columns = {100, 240, 25, 240, 100}, Rows = {22, 320, 8, 32, 8}}
local expanded = Services.VFSService.FileExists('textures/tx_menubook_options_over.dds')

local Journal = {}
Journal.__index = Journal

local function Flip()
    Services.SoundService.playSound('book page')
end

function Journal.new()
    local self = setmetatable({}, Journal)
    self.OpenTopic = function(topic) self:Show('Topic', topic) end
    self.Quests = {}
    self.Topics = {}
    self.Links = {}
    return self
end

local function AddSpacing(document)
    if document.Page.Height > 0 then
        document:AddRow({Text = '', Height = 30, Color = black, Font = document.Font})
    end
end

function Journal:Append(row)
    if row.Topic then
        local responses = self.Topics[row.Topic] or {}
        self.Topics[row.Topic] = responses
        if row.Remove then
            for index, response in responses do
                if response.Info == row.Info then
                    table.remove(responses, index)
                    break
                end
            end
        else
            table.insert(responses, row)
        end
        self.Links[row.Topic] = if #responses > 0 then row.Topic else nil
        return
    end

    if row.Text then
        -- Paginate as private pages arrive, keeping each callback bounded even after FillJournal.
        local document = self.Timeline or Document.Blank(240, 320)
        self.Timeline = document

        AddSpacing(document)
        if document.Page.Height + 32 > document.PageHeight then
            document:NewPage()
        end
        local date = string.format('%d %s (%s %d)', row.Day, Calendar('month' .. row.Month),
            Calendar('day'), row.DaysPassed)
        document:Paragraph(date, red)
        document:Paragraph(row.Text, black, self.Links, self.OpenTopic)
    end

    if not row.Name or row.Name == '' then
        return
    end

    -- Tribunal can split one displayed quest across multiple DIAL records.
    local key = Keywords.Fold(row.Name)
    local quest = self.Quests[key] or {Name = row.Name, Entries = {}}
    self.Quests[key] = quest
    if row.Status == 2 or row.Status == 3 then
        quest.Finished = row.Status == 2
    end
    if row.Text then
        if row.Info and quest.Recovered == row.Info then
            table.remove(quest.Entries, 1)
            quest.Recovered = nil
        end
        table.insert(quest.Entries, {Text = row.Text})
    elseif row.Recovered and row.StageText and row.StageText ~= '' then
        quest.Recovered = row.Info
        table.insert(quest.Entries, {Text = row.StageText})
    end
end

function Journal:Document(kind, name)
    if not kind and self.Timeline then
        return self.Timeline
    end
    local document = Document.Blank(240, 320)
    if not kind then
        document:Paragraph(Engine('JournalEmpty'), red)
        return document
    end

    document:Paragraph(name, red)
    local entries = if kind == 'Topic' then self.Topics[name] else self.Quests[Keywords.Fold(name)].Entries

    for index, row in entries do
        if index > 1 then
            AddSpacing(document)
        end
        local text = if row.Speaker then string.format('%s, "%s"', row.Speaker, row.Text) else row.Text
        document:Paragraph(text, black, self.Links, self.OpenTopic)
    end
    return document
end

local function LastSpread(document)
    return 1 + 2 * math.floor((#document.Pages - 1) / 2)
end

function Journal:Show(kind, name, refresh)
    local book = self.Book
    if kind == 'Topic' and not self.Links[name] then
        kind, name = nil, nil
    end
    local atEnd = book.PageCount and book.First + 1 >= book.PageCount
    self:HideOptions()
    if not self.Kind then
        self.Bookmark = book.First
    end

    local document = self:Document(kind, name)
    local first = if kind then 1 else self.Bookmark
    if refresh then
        first = if not kind and atEnd then LastSpread(document) else book.First
    else
        Flip()
    end
    self.Kind, self.Name = kind, name
    book.Document = document
    book:ShowPages(math.min(first, LastSpread(document)))
    book.Close.Visible = not kind
    book.Return.Visible = kind ~= nil
    if not refresh then
        local focus = if kind then book.Return else book.Close
        focus:Focus()
    end
end

local function Place(widget, x, y, width, height)
    widget.Position = LayoutVector.new(x / 386, 0, y / 350, 0)
    widget.Size = LayoutVector.new(width / 386, 0, height / 350, 0)
    return widget
end

function Journal:TextButton(parent, text, select)
    local control = TextButton.new()
    control.Root.Name = 'IndexEntry'
    control.Label.Text = text
    control.Label.Font = self.Book.Document.DefaultFont
    control.Label.TextSize = math.max(1, math.floor(self.Book.PaperRatio * 16))
    control.Label.TextColor = topicInk
    control.StateChanged:Connect(function(state)
        control.Label.TextColor = if state.Pressed then topicPressed
            elseif state.Hovered or state.Focused then topicHover else topicInk
    end)
    control.Activated:Connect(select)
    control.Root.Parent = parent
    return control
end

function Journal:Index()
    local alphabet = 'ABCDEFGHIJKLMNOPQRSTUVWXYZ'
    local extras, seen = {}, {}
    local cyrillic = false
    for topic in self.Links do
        local code = utf8.codepoint(Keywords.Fold(topic))
        if code >= 0x430 and code <= 0x44F then
            cyrillic = true
        elseif (code < 97 or code > 122) and not seen[code] then
            seen[code] = true
            table.insert(extras, utf8.char(code))
        end
    end
    if cyrillic then
        alphabet = 'АБВГДЕЖЗИЙКЛМНОПРСТУФХЦЧШЩЪЫЬЭЮЯ'
        for topic in self.Links do
            local letter = topic:sub(1, 1):upper()
            if letter:match('[A-Z]') and not table.find(extras, letter) then
                table.insert(extras, letter)
            end
        end
    end
    table.sort(extras)
    alphabet ..= table.concat(extras)
    local length = utf8.len(alphabet)
    local columns = math.max(2, math.ceil(length / 15))
    local rows = math.ceil(length / columns)
    local index = 0
    for _, code in utf8.codes(alphabet) do
        local letter = utf8.char(code)
        local button = self:TextButton(self.Overlay, '( ' .. letter .. ' )', function()
            self:Options('Topics', Keywords.Fold(letter))
        end)
        local width = 216 / columns
        Place(button.Root, 12 + math.floor(index / rows) * width, 10 + index % rows * 16, width, 16)
        self.Initial = self.Initial or button.Root
        index += 1
    end
end

function Journal:List(mode, letter)
    local names = {}
    if mode == 'Quests' then
        for _, quest in self.Quests do
            if self.ShowAll or not quest.Finished then
                table.insert(names, quest.Name)
            end
        end
    else
        for topic in self.Links do
            if Keywords.Fold(topic):sub(1, #letter) == letter then
                table.insert(names, topic)
            end
        end
    end
    table.sort(names, function(a, b) return Keywords.Fold(a) < Keywords.Fold(b) end)

    local scroll = UI.Morrowind.ScrollPanel.new()
    local top = if mode == 'Quests' then 40 else 14
    Place(scroll.Root, 12, top, 222, 252 - top)
    scroll.Root.Parent = self.Overlay
    local offset = 0
    local scale = self.Book.PaperRatio
    for _, name in names do
        local control = self:TextButton(scroll.Content, name, function()
            self:Show(if mode == 'Quests' then 'Quest' else 'Topic', name)
        end)
        control.Label.TextAlignH = Numidium.Enum.Alignment.Start
        local wrapped = Services.FontService:WrapText(name, 207, {Font = control.Label.Font, TextSize = 16})
        control.Label.Text = wrapped
        local height = math.round(#string.split(wrapped, '\n') * 16 * scale)
        control.Root.Size = LayoutVector.new(1, 0, 0, height)
        control.Root.Position = LayoutVector.new(0, 0, 0, offset)
        control.StateChanged:Connect(function(state)
            if state.Focused then
                scroll.Reveal(control.Root)
            end
        end)
        self.Initial = self.Initial or control.Root
        offset += height + math.round(3 * scale)
    end
    scroll.Content.Size = LayoutVector.new(1, 0, 0, offset)
end

function Journal:HideOptions()
    if not self.Overlay then
        return
    end

    self.Overlay:Destroy()
    self.Overlay, self.Initial, self.Mode = nil, nil, nil
    self.Book.Blocked = false
    self.Book.Spread.Enabled = true
    self.Book:ShowPages(self.Book.First)
    self.Book.Take.Visible = true
    self.Book.Close.Visible = not self.Kind
    self.Book.Return.Visible = self.Kind ~= nil
end

function Journal:Options(mode, letter, silent)
    if not silent then
        Flip()
    end
    if self.Overlay then
        self.Overlay:Destroy()
    end
    self.Mode, self.Letter, self.Initial = mode, letter, nil
    local book = self.Book
    book.Blocked = true
    book.Spread.Enabled = false
    for _, widget in {book.Previous, book.Next, book.Take, book.Close, book.Return, book.Right, book.RightNumber} do
        widget.Visible = false
    end

    local overlay = UI.Frame.new()
    overlay.Name = 'JournalOptions'
    overlay.Size = LayoutVector.new(386 / 705, 0, 350 / 390, 0)
    overlay.Position = LayoutVector.new(363 / 705, 0, 0, 0)
    overlay.ZIndex = 1
    overlay.Parent = book.Paper
    self.Overlay = overlay
    self.Scale = book.PaperRatio
    Image.new(overlay, 'textures/tx_menubook_bookmark.dds', LayoutVector.new(1, 0, 1, 0))

    if mode == 'Index' then
        self:Index()
    else
        self:List(mode, letter)
    end

    local function Button(name, x, y, width, action)
        return Place(Reader.Button(overlay, 1, name, action), x, y, width, 32)
    end
    if mode == 'Quests' then
        local width = if self.ShowAll then 96 else 72
        Button(if self.ShowAll then 'ShowActive' else 'ShowAll', 120 - width / 2, 15, width, function()
            self.ShowAll = not self.ShowAll
            self:Options('Quests')
        end)
    end
    if expanded then
        Button('Topics', 28, 265, 56, function() self:Options('Index') end)
        Button('Quests', 156, 265, 56, function() self:Options('Quests') end)
    end
    local cancel = Button('Cancel', 92, 290, 56, function() self:Back() end)
    local focus = self.Initial or cancel
    focus:Focus()
end

function Journal:Back()
    if self.Mode == 'Topics' then
        self:Options('Index')
    elseif self.Overlay then
        self:HideOptions()
        self.Book.Take:Focus()
        Flip()
    elseif self.Kind then
        self:Show()
    else
        self:Close()
    end
end

function Journal:Close()
    self.Book:Destroy()
    self.Book, self.Overlay, self.Kind, self.Mode, self.Name, self.Initial = nil, nil, nil, nil, nil, nil
end

function Journal:Open()
    self.Read()
    local document = self:Document()
    self.Book = Reader.Open(document, function() self:Close() end, {
        Name = 'Journal', First = LastSpread(document), Format = format,
        Action = if expanded then 'Options' else 'Topics',
        OnAction = function() self:Options('Index') end,
        Return = 'Journal', OnReturn = function() self:Show() end,
        Gamepad = function(event)
            if event.ButtonName == 'b' then
                self:Back()
            elseif event.ButtonName == 'y' then
                self:Options('Index')
            else
                return false
            end
            return true
        end,
    })
    Services.UserInputService.KeyDown:Connect(function(event)
        if event.IsRepeat then
            return
        end
        local binding = Services.InputActionService:GetBinding('Journal', 'KeyboardMouse')
        if event.ScanCodeName == 'Escape' then
            self:Back()
        elseif binding and binding.Kind == 'Key' and event.ScanCode == binding.Code then
            self:Close()
        end
    end, self.Book.Root)
    Services.RunService.PreRender:Connect(function()
        if self.Overlay and self.Scale ~= self.Book.PaperRatio then
            self:Options(self.Mode, self.Letter, true)
        end
    end, self.Book.Root)
end

function Journal:Mount()
    local channel = Services.ReplicationService:GetEvent('Numidium.Journal')
    self.Read = PrivatePages.Subscribe(channel, Services.PersistenceService, function(row)
        self:Append(row)
    end, function()
        if self.Book then
            local mode, letter = self.Mode, self.Letter
            self:Show(self.Kind, self.Name, true)
            if mode then
                self:Options(mode, letter, true)
            end
        end
    end)

    Services.PlayerControlService.InputStep:Connect(function(state)
        local actor = Services.PlayerService.LocalPlayer.Actor
        if not self.Book and state.UiEnabled and state.Window == 'None' and not state.Dead
            and not Services.UIService:IsInputCaptured() and not Numidium.MorrowindServices.InteractionService:GetCurrent()
            and actor and actor:GetAttribute('MagicMenuEnabled') ~= false
            and Services.InputActionService:WasPressed('Journal') then
            self:Open()
        end
    end)
end

return table.freeze(Journal)
