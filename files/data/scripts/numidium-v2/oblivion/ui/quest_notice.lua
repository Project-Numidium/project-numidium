local UI = Numidium.UI
local Services = Numidium.Services
local Alignment = Numidium.Enum.Alignment
local Artwork = require('scripts.numidium-v2.oblivion.ui.components.artwork')
local Button = require('scripts.numidium-v2.oblivion.ui.components.button')
local Theme = require('scripts.numidium-v2.oblivion.ui.theme')
local QuestNotice = {}
QuestNotice.__index = QuestNotice

local months = {
    'Morning Star', "Sun's Dawn", 'First Seed', "Rain's Hand", 'Second Seed', 'Mid Year',
    "Sun's Height", 'Last Seed', 'Hearthfire', 'Frostfall', "Sun's Dusk", 'Evening Star',
}

local function FormatDate(day, month, year)
    local suffixes = {'st', 'nd', 'rd'}
    local suffix = if day >= 11 and day <= 13 then 'th' else suffixes[day % 10] or 'th'

    return string.format('%d%s of %s, 3E%d', day, suffix, months[month], year)
end

local function Key(action)
    local binding = Services.InputActionService:GetBinding(action, 'KeyboardMouse')
    return if binding then binding.DisplayName else action
end

local actions = {
    forward = 'MoveForward', back = 'MoveBackward', sldleft = 'MoveLeft', sldright = 'MoveRight', run = 'Run',
    activate = 'Activate', jump = 'Jump', sneak = 'Sneak', ready = 'Ready', attack = 'Attack', block = 'Block',
}

local function FormatEntry(text)
    return (text:gsub('&sUActn(%w+);', function(token)
        local action = actions[string.lower(token)]
        return if action then 'push ' .. Key(action) else token
    end))
end

local function Label(parent, color, centered)
    local label = UI.TextLabel.new()
    label.TextColor = color
    label.TextAlignH = if centered then Alignment.Center else Alignment.Start
    label.TextAlignV = Alignment.Center
    label.Parent = parent
    return label
end

function QuestNotice.new(owner)
    local self = setmetatable({}, QuestNotice)
    self.Owner = owner
    self.Queue = {}
    self.Root = UI.Frame.new()
    self.Root.Name = 'QuestNotice'
    self.Root.Visible = false
    self.Root.Overlay = true
    self.Root.ZIndex = 5
    self.Root.Parent = owner.Root
    self.Content = UI.Frame.new()
    self.Content.Size = UI.LayoutVector.new(1, 0, 1, 0)
    self.Content.ZIndex = 1
    self.Content.Parent = self.Root
    self.Title = Label(self.Content, Theme.Normal, true)
    self.Name = Label(self.Content, Theme.QuestTitle)
    self.Date = Label(self.Content, Theme.QuestDate)
    self.Date.Font = Theme.GetSmallFont()
    self.Body = Label(self.Content, Theme.Normal)
    self.Body.TextWrapped = true
    self.Body.TextAlignV = Alignment.Start
    self.Continue = Button.new('Continue', 'Continue')
    -- Composite the focus paper and caption together above the quest parchment.
    self.Continue.Root.Overlay = true
    self.Continue.Root.ZIndex = 1
    self.Continue.Root.Parent = self.Content
    self.Continue.Activated:Connect(function() self:Close() end)
    return self
end

function QuestNotice:Resize(width, height)
    local scale = math.min(width / 920, height / 960)
    local function Pixels(n)
        return math.round(n * scale)
    end

    local w, h = Pixels(888), Pixels(454)
    Artwork.Place(self.Root, math.floor((width - w) / 2), math.floor((height - h) / 2), w, h)
    if self.Paper then
        self.Paper:Destroy()
    end

    self.Paper = UI.Frame.new()
    self.Paper.Size = UI.LayoutVector.new(1, 0, 1, 0)
    self.Paper.Parent = self.Root
    Artwork.Panel(self.Paper, w, h, scale)
    Artwork.Region(self.Paper, Theme.Separator, scale, Pixels(60), Pixels(98), Pixels(768), Pixels(3))
    self.Title.TextSize = Pixels(28)
    self.Name.TextSize = Pixels(28)
    self.Date.TextSize = Pixels(22)
    self.Body.TextSize = Pixels(28)
    Artwork.Place(self.Title, 0, Pixels(42), w, Pixels(56))
    Artwork.Image(self.Paper, self.Icon, Pixels(54), Pixels(112), Pixels(64), Pixels(64))
    Artwork.Place(self.Name, Pixels(126), Pixels(111), Pixels(706), Pixels(38))
    Artwork.Place(self.Date, Pixels(126), Pixels(147), Pixels(706), Pixels(26))
    Artwork.Place(self.Body, Pixels(54), Pixels(190), Pixels(780), Pixels(147))
    local buttonWidth = Button.ResizeChoice(self.Continue, Pixels(28), scale)
    self.Continue.Root.Position = UI.LayoutVector.new(0, math.floor((w - buttonWidth) / 2), 0, Pixels(335))
end

function QuestNotice:Enqueue(id, stage, status, day, month, year, index)
    local records = Services.RecordService
    local quest = records:GetRecord(id) or records:GetByEditorId('QUST', id)
    local icon = Theme.QuestIcon
    local entry = quest and quest.StageEntries and index and quest.StageEntries[index]
    if quest and quest.QuestIcon and quest.QuestIcon ~= '' then
        local path = string.lower(quest.QuestIcon):gsub(string.char(92), '/')
        icon = {Source = 'textures/menus/icons/' .. path, Width = 64, Height = 64}
    end

    table.insert(self.Queue, {
        Status = status, Name = if quest and quest.Name ~= '' then quest.Name else id,
        Icon = icon, Date = FormatDate(day, month, year),
        Text = if entry and entry.Stage == stage then FormatEntry(entry.Text or '') else '',
    })
end

function QuestNotice:Update()
    if #self.Queue == 0 or self.Capture or Services.UIService:IsInputCaptured() then
        return
    end

    local item = table.remove(self.Queue, 1)
    self.Title.Text = 'Quest ' .. item.Status
    self.Name.Text = item.Name
    self.Date.Text = item.Date
    self.Body.Text = item.Text
    self.Icon = item.Icon
    self.Root.Visible = true
    self.Owner.Modal = self
    self:Resize(UI.GetViewportSize())
    -- Only a private world grants a simulation pause.
    self.Pause = Services.TimeService:Pause()
    self.Capture = Services.UIService:CaptureInput(self.Root, {
        InitialFocus = self.Continue.Root,
        CursorMode = Numidium.Enum.CursorMode.Free,
    })
    Theme.PlaySound(if item.Status == 'added' then Theme.Sounds.QuestNew else Theme.Sounds.QuestUpdate)
end

function QuestNotice:Close()
    if self.Capture then
        self.Root.Visible = false
        self.Capture:Release()
        self.Capture = nil
        if self.Pause then
            self.Pause:Release()
            self.Pause = nil
        end
        self.Owner.Modal = nil
    end
end

function QuestNotice:OnInput(key)
    if key == 'Escape' or key == 'b' or key == 'start' then
        self.Continue:FireActivated()
    end
end

return table.freeze(QuestNotice)
