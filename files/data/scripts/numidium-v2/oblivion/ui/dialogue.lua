local UI = Numidium.UI
local Services = Numidium.Services
local Alignment = Numidium.Enum.Alignment
local LayoutVector = UI.LayoutVector
local Button = require('scripts.numidium-v2.ui.components.button')
local TextButton = require('scripts.numidium-v2.ui.components.text_button')
local TopicButton = require('scripts.numidium-v2.oblivion.ui.components.button')
local Artwork = require('scripts.numidium-v2.oblivion.ui.components.artwork')
local Slider = require('scripts.numidium-v2.oblivion.ui.components.slider')
local Theme = require('scripts.numidium-v2.oblivion.ui.theme')
local art = Theme.Dialogue
local font = 'Oblivion.Shadowed'
local Dialogue = {}
Dialogue.__index = Dialogue

local function Label(parent, alignment)
    local label = UI.TextLabel.new()
    label.TextAlignH = alignment
    label.TextAlignV = Alignment.Center
    label.Font = font
    label.TextColor = Theme.Highlight
    label.Parent = parent
    return label
end

local function Highlighted(button)
    local device = Services.UserInputService:GetLastInputDevice()
    local navigating = device == Numidium.Enum.InputDevice.Keyboard or device == Numidium.Enum.InputDevice.Controller
    return button.Pressed or button.Hovered or (navigating and button.Focused)
end

function Dialogue.new(owner)
    local self = setmetatable({}, Dialogue)
    self.Owner = owner
    self.Root = UI.Frame.new()
    self.Root.Name = 'Dialogue'
    self.Root.Size = LayoutVector.new(1, 0, 1, 0)
    self.Root.Overlay = true
    self.Root.ZIndex = 3
    self.Root.Visible = false
    self.Root.Parent = owner.Root

    self.Name = Label(self.Root, Alignment.End)
    self.Description = Label(self.Root, Alignment.Center)
    self.Description.TextColor = art.Subtitle
    self.Description.TextWrapped = true

    self.Skip = Button.new()
    self.Skip.Root.Name = 'SkipResponse'
    self.Skip.Root.Size = LayoutVector.new(1, 0, 1, 0)
    self.Skip.Root.ZIndex = 1
    self.Skip.Root.Visible = false
    self.Skip.Root.Parent = self.Root
    self.Skip.Activated:Connect(function()
        if self.Line then
            self.Owner.Speech:Skip(self.Line)
        end
    end)

    self.Viewport = UI.Frame.new()
    self.Viewport.Parent = self.Root
    self.List = UI.Frame.new()
    self.List.Parent = self.Viewport
    self.Buttons = {}
    self.Scroll = Slider.new(self.Root, function(value) self:ScrollTo(value) end, true)

    local exit = TextButton.new()
    exit.Root.Name = 'Goodbye'
    exit.Root.Parent = self.Root
    self.Icon = Artwork.Image(exit.Root, art.Goodbye, 0, 0, 0, 0)
    exit.StateChanged:Connect(function()
        self.Icon.Source = if Highlighted(exit) then art.GoodbyeHit.Source else art.Goodbye.Source
    end)
    exit.Activated:Connect(function() self:Exit() end)
    self.ExitButton = exit

    Services.UserInputService.PointerWheel:Connect(function(event)
        if self.Capture and not self.Line and self.Scroll.Maximum > 0 then
            self:ScrollTo(self.Scroll.Value - math.sign(event.DeltaY) * self.Scroll.Step)
        end
    end, self.Root)
    return self
end

function Dialogue:CreateTopic(index)
    local button = TopicButton.new('Topic' .. index, '')
    button.ClickSound = nil
    button.Root.Parent = self.List
    button.Label.TextAlignH = Alignment.Start
    button.Label.TextAlignV = Alignment.Center
    button.Label.TextWrapped = true
    button.Label.Font = font
    button.Activated:Connect(function()
        if self.Capture and not self.Line and not self.Waiting then
            self.Waiting = true
            self.Items[index].Select()
        end
    end)
    self.Buttons[index] = button
    return button
end

function Dialogue:ScrollTo(offset)
    self.Scroll.Value = math.clamp(offset, 0, self.Scroll.Maximum)
    self.Scroll:UpdateThumb()
    self.List.Position = LayoutVector.new(0, 0, 0, -self.Scroll.Value)
end

function Dialogue:Resize(width, height)
    local scale = math.min(width / 1280, height / 960)
    local function Pixels(value)
        return math.round(scale * value)
    end

    local size = math.max(1, Pixels(28))
    local style = {Font = font, TextSize = size}
    local left = Pixels(120)
    local top = height - Pixels(340)
    local listHeight = Pixels(240)
    local listWidth = width - left * 2

    self.Description.TextSize = math.max(1, Pixels(32))
    self.CaptionWidth = listWidth
    self.CaptionBottom = height - Pixels(104)
    self:LayoutCaption()

    self.Name.TextSize = self.Description.TextSize
    Artwork.Place(self.Name, left, height - Pixels(92), width - left - Pixels(27), Pixels(54))
    Artwork.Place(self.ExitButton.Root, left - Pixels(6), height - Pixels(87), Pixels(50), Pixels(50))
    Artwork.Place(self.Icon, 0, 0, Pixels(64), Pixels(64))

    local inset = Pixels(10)
    Artwork.Place(self.Viewport, left - inset, top, listWidth + 2 * inset, listHeight)
    local y = 0
    self.Bounds = {}
    for index, item in self.Items do
        local button = self.Buttons[index] or self:CreateTopic(index)
        local text = Services.FontService:WrapText(item.Text, listWidth, style)
        local extent = Services.FontService:MeasureText(text, style)
        local row = math.max(Pixels(52), extent.Y + Pixels(12))

        button.Root.Visible = true
        button.Label.TextColor = if item.Heard then art.Heard else Theme.Highlight
        button.Label.Text = text
        local width = math.min(listWidth, extent.X + Pixels(6)) + 2 * inset
        TopicButton.ResizeTopic(button, size, scale, width, row)
        Artwork.Place(button.Root, 0, y, width, row)
        Artwork.Place(button.Label, inset, 0, width - 2 * inset, row)
        self.Bounds[index] = {Top = y, Bottom = y + row}
        y += row
    end
    for index = #self.Items + 1, #self.Buttons do
        self.Buttons[index].Root.Visible = false
    end
    self.List.Size = LayoutVector.new(1, 0, 0, y)
    self.ListHeight = listHeight
    self.Scroll.Step = math.max(1, Pixels(52))

    -- The ornamental rail remains beside short lists. Only overflow needs a draggable marker.
    local scroll = self.Scroll
    local length, cap, cross = Pixels(346), Pixels(48), Pixels(48)
    local maximum = math.max(0, y - listHeight)

    Artwork.Place(scroll.Root, Pixels(48), height - Pixels(382), cross, length)
    scroll:CreateTrack(length, cap, Pixels(48), cross, 0)
    local inset = Pixels(34)
    Artwork.Region(scroll.Track, art.Line, scale, Pixels(16), inset, Pixels(16), length - 2 * inset)
    Artwork.Image(scroll.Track, art.Up, Pixels(7), 0, cross, cap)
    Artwork.Image(scroll.Track, art.Down, Pixels(7), length - cap, cross, cap)
    Artwork.Image(scroll.Thumb, art.Marker, Pixels(7), 0, cross, Pixels(48))
    scroll.Thumb.Visible = maximum > 0
    scroll:SetRange(0, maximum, scroll.Value)
    self:ScrollTo(scroll.Value)
end

function Dialogue:LayoutCaption()
    local size = self.Description.TextSize
    local options = {Font = font, TextSize = size}
    local text = Services.FontService:WrapText(self.Line and self.Line.Text or '', self.CaptionWidth, options)
    local height = Services.FontService:MeasureText(text, options).Y + math.ceil(size * 0.45)

    self.Description.Text = text
    self.Description.Size = LayoutVector.new(0, self.CaptionWidth, 0, height)
    self.Description.Position = LayoutVector.new(0.5, -math.floor(self.CaptionWidth / 2), 0, self.CaptionBottom - height)
end

function Dialogue:CurrentLine()
    local channel = self.Owner.Speech.Channels[self.SpeakerId]
    return channel and (channel.Current or channel.Queue[1])
end

function Dialogue:UpdateLine()
    local line = self:CurrentLine()

    if not line and self.AutoClose and not self.Waiting then
        self.Waiting = true
        self.Goodbye()
        return
    end
    if self.Line == line then
        return
    end

    self.Line = line
    self:LayoutCaption()
    self:UpdateControls():Focus()
end

function Dialogue:UpdateControls()
    local speaking = self.Line ~= nil
    self.Skip.Root.Visible = speaking
    self.Description.Visible = speaking
    self.Viewport.Visible = not speaking
    self.Scroll.Root.Visible = not speaking
    self.ExitButton.Root.Visible = not speaking and self.Goodbye ~= nil
    if speaking then
        return self.Skip.Root
    end
    return if #self.Items > 0 then self.Buttons[1].Root else self.ExitButton.Root
end

function Dialogue:Show(speaker, items, goodbye, cancel)
    self.AutoClose = false
    self.Items = items
    self.Waiting = false
    self.Goodbye = goodbye
    self.Cancel = cancel
    self.Name.Text = speaker.Name
    self.SpeakerId = tonumber(speaker.Id)
    self.Line = self:CurrentLine()
    self.Scroll.Value = 0
    self.Owner.Modal = self
    self:Resize(UI.GetViewportSize())
    self.Root.Visible = true
    self.Root:BringToFront()

    local focus = self:UpdateControls()
    if self.Capture then
        focus:Focus()
        return
    end

    local npc = speaker.Record
    local race = npc and npc.RaceId and Services.RecordService:GetRecord(npc.RaceId)
    local scale = if race then (if npc.IsFemale then race.FemaleHeight else race.MaleHeight) else 1

    Services.CameraService:SetSceneFocus(speaker.Id, 115.5 * scale, 47 * scale, 0.5, 54)
    self.Pause = Services.TimeService:Pause()
    self.Capture = Services.UIService:CaptureInput(self.Root, {
        InitialFocus = focus,
        CursorMode = Numidium.Enum.CursorMode.Free,
    })
end

function Dialogue:Close()
    if not self.Capture then
        return
    end

    self.Root.Visible = false
    self.Capture:Release()
    self.Capture = nil
    if self.Pause then
        self.Pause:Release()
        self.Pause = nil
    end
    Services.CameraService:SetSceneFocus(nil)
    self.Owner.Modal = nil
    self.Line = nil
    self.SpeakerId = nil
    self.Items = nil
    self.Goodbye = nil
    self.Cancel = nil
end

function Dialogue:Exit()
    if self.Capture and not self.Waiting then
        Theme.PlaySound(Theme.Sounds.Cancel)
        if self.Goodbye then
            self.Waiting = true
            self.Goodbye()
        elseif self.Cancel then
            self.Cancel()
        end
    end
end

function Dialogue:OnInput(key)
    if self.Line then
        if key == 'Escape' or key == 'b' then
            self.Skip:FireActivated()
        end
        return
    end

    if key == 'Escape' or key == 'b' then
        self:Exit()
        return
    end

    local up = key == 'Up' or key == 'dpup'
    if not up and key ~= 'Down' and key ~= 'dpdown' and key ~= 'Tab' then
        return
    end

    local count = #self.Items + (if self.Goodbye then 1 else 0)
    if count == 0 then
        return
    end

    local index = count
    for i = 1, #self.Items do
        if self.Buttons[i].Focused then
            index = i
            break
        end
    end
    index = (index - 1 + (if up then -1 else 1)) % count + 1
    local bounds = self.Bounds[index]
    if bounds then
        local first = math.min(bounds.Top, bounds.Bottom - self.ListHeight)
        self:ScrollTo(math.clamp(self.Scroll.Value, first, bounds.Top))
        self.Buttons[index].Root:Focus()
    else
        self.ExitButton.Root:Focus()
    end
end

return table.freeze(Dialogue)
