local UI = Numidium.UI
local Services = Numidium.Services
local LayoutVector = UI.LayoutVector
local GridTrack = UI.GridTrack
local Alignment = Numidium.Enum.Alignment
local DominantAxis = Numidium.Enum.DominantAxis
local Layout = require('scripts.numidium-v2.ui.layout')
local TextButton = require('scripts.numidium-v2.ui.components.text_button')
local Button = require('scripts.numidium-v2.ui.components.button')
local Image = require('scripts.numidium-v2.morrowind.ui.components.image')
local Document = require('scripts.numidium-v2.morrowind.ui.reader.document')

local FontColor = require('scripts.numidium-v2.morrowind.ui.components.font_color')
local linkInk = FontColor('journal_link', '#263282')
local linkHover = FontColor('journal_link_over', '#990000')
local linkPressed = FontColor('journal_link_pressed', '#730000')

local fill = LayoutVector.new(1, 0, 1, 0)
local bookTexture = 'textures/tx_menubook.dds'
local scrollTexture = 'textures/scroll.dds'
local buttons = {
    Take = {
        Idle = 'textures/tx_menubook_take_idle.dds',
        Over = 'textures/tx_menubook_take_over.dds',
        Pressed = 'textures/tx_menubook_take_pressed.dds',
    },
    Close = {
        Idle = 'textures/tx_menubook_close_idle.dds',
        Over = 'textures/tx_menubook_close_over.dds',
        Pressed = 'textures/tx_menubook_close_pressed.dds',
    },
    Prev = {
        Idle = 'textures/tx_menubook_prev_idle.dds',
        Over = 'textures/tx_menubook_prev_over.dds',
        Pressed = 'textures/tx_menubook_prev_pressed.dds',
    },
    Next = {
        Idle = 'textures/tx_menubook_next_idle.dds',
        Over = 'textures/tx_menubook_next_over.dds',
        Pressed = 'textures/tx_menubook_next_pressed.dds',
    },
}

for name, file in {Options = 'options', Topics = 'topics', Quests = 'quests', Journal = 'journal',
    Cancel = 'cancel', ShowAll = 'quests_all', ShowActive = 'quests_active'} do
    local base = 'textures/tx_menubook_' .. file
    buttons[name] = {Idle = base .. '_idle.dds', Over = base .. '_over.dds', Pressed = base .. '_pressed.dds'}
end

local Reader = {}
Reader.__index = Reader

local function Tracks(...)
    local tracks = {}

    for _, weight in ipairs({...}) do
        table.insert(tracks, GridTrack.Fraction(weight))
    end

    return tracks
end

local function CreateButton(parent, column, name, onActivate)
    local button = Button.new()
    button.Root.Name = name
    button.Root.Size = fill
    button.Root.GridColumn = column
    button.Root.Parent = parent

    local textures = buttons[name]
    local clip = button.Root
    local imageSize = fill

    if name == 'Next' then
        -- The stock 64px hover texture has a white strip starting at column 57.
        -- Clip the unused margin without moving the lettering or reducing the hit area.
        clip = UI.Frame.new()
        clip.Size = LayoutVector.new(54 / 64, 0, 1, 0)
        clip.Parent = button.Root
        imageSize = LayoutVector.new(64 / 54, 0, 1, 0)
    elseif name == 'ShowAll' or name == 'ShowActive' then
        -- The original TextureRect crops the unused right side of these 128px images.
        imageSize = LayoutVector.new(128 / (if name == 'ShowAll' then 72 else 96), 0, 1, 0)
    end

    local image = Image.new(clip, textures.Idle, imageSize)

    button.StateChanged:Connect(function(state)
        local highlighted = state.Hovered or state.Focused
        image.Source = if state.Pressed then textures.Pressed elseif highlighted then textures.Over else textures.Idle
    end)

    button.Activated:Connect(onActivate)
    return button.Root
end

local function CreatePaper(parent, texture, width, height)
    local paper = UI.Frame.new()
    -- JournalBooks fits a 600 by 520 reference area inside the viewport.
    paper.Size = LayoutVector.new(width / 600, 0, height / 520, 0)
    paper.AspectRatio = width / height
    paper.GridAlignSelf = Alignment.Center
    paper.GridJustifySelf = Alignment.Center
    paper.Parent = parent

    Image.new(paper, texture, fill)
    return paper
end

local function CreateSpans(column, row, ratio, height)
    local line = Layout.Row(column)
    line.Size = LayoutVector.new(1, 0, 0, height)
    local size = math.max(1, math.floor(row.Height * ratio))
    for _, span in row.Spans do
        local width = Services.FontService:MeasureText(span.Text, {Font = row.Font, TextSize = size}).X
        local bounds = LayoutVector.new(0, width, 0, height)
        local label
        if span.Target then
            local button = TextButton.new()
            button.Root.Name = 'BookLink'
            button.Root.Size = bounds
            button.Root.Parent = line
            label = button.Label
            label.TextColor = linkInk
            button.StateChanged:Connect(function(state)
                label.TextColor = if state.Pressed then linkPressed
                    elseif state.Hovered or state.Focused then linkHover else linkInk
            end)
            button.Activated:Connect(function() row.Activate(span.Target) end)
        else
            label = UI.TextLabel.new()
            label.Size = bounds
            label.TextColor = row.Color
            label.Parent = line
        end
        label.Font, label.TextSize, label.Text = row.Font, size, span.Text
        label.TextAlignH = Alignment.Start
    end
end

local function CreatePage(parent, page, width, ratio)
    local column = Layout.Column(parent)
    column.Size = LayoutVector.new(0, math.floor(width * ratio), 0, if page then math.round(page.Height * ratio) else 0)
    column.FlexAlignItems = Alignment.Start

    if not page then
        return column
    end

    -- Round shared row edges so fractional line heights never accumulate into a clipped page.
    local top = 0

    for _, row in ipairs(page.Rows) do
        local bottom = top + row.Height
        local height = math.round(bottom * ratio) - math.round(top * ratio)
        top = bottom

        if row.Resolve then
            row.Spans = row.Resolve(row.Line)
            row.Resolve = nil
        end
        if row.Spans then
            CreateSpans(column, row, ratio, height)
        elseif row.Source then
            local image = Image.new(column, row.Source, LayoutVector.new(0, math.round(row.Width * ratio), 0, height))
            image.FlexAlignSelf = row.Alignment
        else
            local label = UI.TextLabel.new()
            label.Size = LayoutVector.new(1, 0, 0, height)
            label.Font = row.Font
            label.TextSize = math.max(1, math.floor(row.Height * ratio))
            label.TextColor = row.Color
            label.TextAlignH = row.Alignment
            label.Text = row.Text
            label.Parent = column
        end
    end

    return column
end

function Reader.new(page, submit)
    local record = page.Target.Record
    local document = Document.new(record, Services.PlayerService.LocalPlayer.Actor)
    return Reader.Open(document, submit, {Scroll = record.IsScroll, CanTake = #page.Options > 0})
end

Reader.Button = CreateButton

function Reader.Open(document, submit, options)
    local self = setmetatable({}, Reader)
    self.Document = document
    self.Submit = submit
    self.Options = options
    self.First = options.First
    self.CanTake = options.CanTake

    self.Root = UI.Frame.new()
    self.Root.Size = fill
    self.Root.Name = options.Name or (if options.Scroll then 'ScrollReader' else 'BookReader')
    self.Root.Overlay = true
    self.Root.ZIndex = 58
    self.Root.Parent = UI.Root
    self.Layer = Layout.Cell(self.Root)

    if options.Scroll then
        self:CreateScroll()
    else
        self:CreateBook()
    end

    self:Reflow()
    Services.RunService.PreRender:Connect(function() self:Reflow() end, self.Root)

    self.Take.Visible = options.Action ~= nil or self.CanTake
    self.Capture = Services.UIService:CaptureInput(self.Root, {InitialFocus = self.Close, Pause = true})
    Services.UserInputService.KeyDown:Connect(function(event) self:OnKeyDown(event.ScanCodeName) end, self.Root)

    Services.SoundService.playSound(if options.Scroll then 'scroll' else 'book open')
    return self
end

function Reader:TakeItem()
    if self.CanTake and self.Submit(1) then
        self.Taking = true
    end
end

function Reader:Reflow()
    local width, height = UI.GetViewportSize()

    if (width == self.Width and height == self.Height) or width <= 0 or height <= 0 then
        return
    end

    self.Width, self.Height = width, height
    self.Paper.DominantAxis = if width / 600 < height / 520 then DominantAxis.X else DominantAxis.Y

    local ratio = math.min(width / 600, height / 520)
    local previous = self.PaperRatio
    self.PaperRatio = ratio

    if self.Scroll then
        local page = self.Document.Pages[1]
        local offset = 0

        if self.ScrollPage then
            local _, y = self.Scroll.GetPosition()
            offset = y * ratio / previous
            self.ScrollPage:Destroy()
        end

        self.Scroll.Content.Size = LayoutVector.new(1, 0, 0, math.round(page.Height * ratio))
        self.ScrollPage = CreatePage(self.Scroll.Content, page, self.Document.Width, ratio)
        self.Scroll.SetPosition(0, offset)
    else
        self:ShowPages(self.First or 1)
    end
end

function Reader:CreateScroll()
    self.Paper = CreatePaper(self.Layer, scrollTexture, 512, 372)

    local header = Layout.Grid(self.Paper, Tracks(12, 64, 339, 64, 33), Tracks(14, 38, 320))
    self.Take = CreateButton(header, 2, 'Take', function() self:TakeItem() end)
    self.Take.GridRow = 2
    self.Take.AspectRatio = 2
    self.Take.GridAlignSelf = Alignment.Start

    self.Close = CreateButton(header, 4, 'Close', function() self.Submit(0) end)
    self.Close.GridRow = 2
    self.Close.AspectRatio = 2
    self.Close.GridAlignSelf = Alignment.End

    local area = Layout.Grid(self.Paper, Tracks(60, 410, 42), Tracks(84, 235, 53))
    self.Scroll = UI.Morrowind.ScrollPanel.new()
    self.Scroll.Root.GridColumn = 2
    self.Scroll.Root.GridRow = 2
    self.Scroll.Root.Parent = area
end

function Reader:CreateBook()
    -- The texture has transparent margins on both sides of the binding.
    local format = self.Options.Format
    if format then
        self.Paper = CreatePaper(self.Layer, bookTexture, format.Width, format.Height)
        self.Spread = Layout.Grid(self.Paper, Tracks(table.unpack(format.Columns)), Tracks(table.unpack(format.Rows)))
    else
        self.Paper = CreatePaper(self.Layer, bookTexture, 728, 398)
        self.Spread = Layout.Grid(self.Paper, Tracks(101, 250, 30, 250, 97), Tracks(15, 328, 15, 32, 8))
    end

    local left = self:CreateFooter(self.Spread, 2)
    local right = self:CreateFooter(self.Spread, 4)

    self.Take = CreateButton(left, 2, self.Options.Action or 'Take', self.Options.OnAction or function() self:TakeItem() end)
    if self.Options.Return then
        self.Return = CreateButton(right, 4, self.Options.Return, self.Options.OnReturn)
        self.Return.Visible = false
    end
    self.Previous = CreateButton(left, 4, 'Prev', function() self:Turn(-1) end)
    self.Next = CreateButton(right, 2, 'Next', function() self:Turn(1) end)
    self.Close = CreateButton(right, 4, 'Close', function() self.Submit(0) end)

    self.LeftNumber = self:CreatePageNumber(left)
    self.RightNumber = self:CreatePageNumber(right)

    Services.UserInputService.PointerWheel:Connect(function(event)
        if event.DeltaY ~= 0 then
            self:Turn(if event.DeltaY < 0 then 1 else -1)
        end
    end, self.Root)

    Services.UserInputService.GamepadButtonDown:Connect(function(event)
        if self.Options.Gamepad and self.Options.Gamepad(event) then
            return
        elseif event.ButtonName == 'leftshoulder' then
            self:Turn(-1)
        elseif event.ButtonName == 'rightshoulder' then
            self:Turn(1)
        end
    end, self.Root)
end

function Reader:CreateFooter(parent, column)
    local footer = Layout.Grid(parent, Tracks(10, 64, 102, 64, 10), Tracks(1))

    footer.GridColumn = column
    footer.GridRow = 4
    return footer
end

function Reader:CreatePageNumber(parent)
    local label = UI.TextLabel.new()
    label.GridColumn = 3
    label.GridAlignSelf = Alignment.Start
    label.Size = LayoutVector.new(1, 0, 0.5, 0)
    label.TextColor = Numidium.Colors:FromRGB(0, 0, 0)
    label.TextAlignH = Alignment.Center
    label.Parent = parent

    return label
end

function Reader:ShowPages(first)
    if self.Left then
        self.Left:Destroy()
        self.Right:Destroy()
    end

    local pages = self.Document.Pages
    local width = self.Document.Width

    self.First = first
    self.Left = CreatePage(self.Spread, pages[first], width, self.PaperRatio)
    self.Left.GridColumn, self.Left.GridRow = 2, 2
    self.Left.GridAlignSelf = Alignment.Start

    self.Right = CreatePage(self.Spread, pages[first + 1], width, self.PaperRatio)
    self.Right.GridColumn, self.Right.GridRow = 4, 2
    self.Right.GridAlignSelf = Alignment.Start

    for _, label in ipairs({self.LeftNumber, self.RightNumber}) do
        label.Font = self.Document.DefaultFont
        label.TextSize = math.max(1, math.floor(16 * self.PaperRatio))
    end

    self.RightNumber.Visible = true
    self.LeftNumber.Text = tostring(first)
    self.RightNumber.Text = if self.Options.Format and not pages[first + 1] then '' else tostring(first + 1)
    self.Previous.Visible = first > 1
    self.Next.Visible = first + 2 <= #pages
    if self.Blocked then
        self.Previous.Visible, self.Next.Visible = false, false
        self.Right.Visible, self.RightNumber.Visible = false, false
    end
end

function Reader:Turn(direction)
    if self.Blocked then
        return
    end
    local first = self.First + 2 * direction

    if first < 1 or first > #self.Document.Pages then
        return
    end

    local focus = Services.UIService:GetFocusedWidget()
    self:ShowPages(first)

    if focus == self.Next and not self.Next.Visible then
        self.Previous:Focus()
    elseif focus == self.Previous and not self.Previous.Visible then
        self.Next:Focus()
    end

    Services.SoundService.playSound(if direction > 0 and not self.Options.Format then 'book page2' else 'book page')
end

function Reader:OnKeyDown(key)
    if self.Scroll then
        local _, y = self.Scroll.GetPosition()

        local step = 40 * self.PaperRatio
        local jump = self.Scroll.Root.AbsoluteSize.Y - 16 * self.PaperRatio

        if key == 'PageDown' or key == 'Down' then
            self.Scroll.SetPosition(0, y + (if key == 'Down' then step else jump))
        elseif key == 'PageUp' or key == 'Up' then
            self.Scroll.SetPosition(0, y - (if key == 'Up' then step else jump))
        end
    elseif key == 'PageDown' or key == 'Right' or key == 'Down' then
        self:Turn(1)
    elseif key == 'PageUp' or key == 'Left' or key == 'Up' then
        self:Turn(-1)
    end
end

function Reader:Destroy()
    -- Taking the document already plays the inventory pickup sound.
    if not self.Taking then
        Services.SoundService.playSound(if self.Scroll then 'scroll' else 'book close')
    end

    self.Capture:Release()
    self.Root:Destroy()
end

return table.freeze(Reader)
